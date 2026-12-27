#include <iostream>
#include "scheduler/job_scheduler.h"
#include "core/job.h"

#include <stdexcept>
#include <type_traits>
#include <nlohmann/json.hpp>

using namespace std;
using json = nlohmann::json;

// Convert JobType enum into a string
static string job_type_to_string(JobType type)
{
    switch (type)
    {
    case JobType::SUM_RANGE:
        return "SUM_RANGE";

    case JobType::PYTHON_SCRIPT:
        return "PYTHON_SCRIPT";

    case JobType::ML_TRAINING:
        return "ML_TRAINING";

    case JobType::ML_INFERENCE:
        return "ML_INFERENCE";

    case JobType::DATA_PROCESSING:
        return "DATA_PROCESSING";

    case JobType::NATIVE_EXECUTABLE:
        return "NATIVE_EXECUTABLE";

    case JobType::CODE_COMPILATION:
        return "CODE_COMPILATION";

    case JobType::AUTOMATED_TESTING:
        return "AUTOMATED_TESTING";
    }

    return "UNKNOWN";
}

// Convert JobPriority enum into an integer
static int job_priority_to_int(JobPriority priority)
{
    switch (priority)
    {
    case JobPriority::LOW:
        return 0;

    case JobPriority::NORMAL:
        return 1;

    case JobPriority::HIGH:
        return 2;
    }

    return 1;
}

// Convert JobPayload variant into JSON
static json payload_to_json(const JobPayload &payload)
{
    return visit(
        [](const auto &p) -> json
        {
            using T = decay_t<decltype(p)>;

            if constexpr (is_same_v<T, SumPayload>)
            {
                return {
                    {"start", p.start},
                    {"end", p.end}};
            }

            else if constexpr (is_same_v<T, PythonPayload>)
            {
                return {
                    {"script_path", p.script_path},
                    {"arguments", p.arguments}};
            }

            else if constexpr (is_same_v<T, MLTrainingPayload>)
            {
                return {
                    {"script_path", p.script_path},
                    {"dataset_path", p.dataset_path},
                    {"model_output_path", p.model_output_path},
                    {"parameters", p.parameters}};
            }

            else if constexpr (is_same_v<T, MLInferencePayload>)
            {
                return {
                    {"script_path", p.script_path},
                    {"model_path", p.model_path},
                    {"input_path", p.input_path}};
            }

            else if constexpr (is_same_v<T, DataProcessingPayload>)
            {
                return {
                    {"script_path", p.script_path},
                    {"input_path", p.input_path},
                    {"output_path", p.output_path}};
            }

            else if constexpr (is_same_v<T, NativeExecutablePayload>)
            {
                return {
                    {"executable_path", p.executable_path},
                    {"arguments", p.arguments}};
            }

            else if constexpr (is_same_v<T, CompilationPayload>)
            {
                return {
                    {"source_path", p.source_path},
                    {"output_path", p.output_path},
                    {"compiler", p.compiler}};
            }

            else if constexpr (is_same_v<T, TestingPayload>)
            {
                return {
                    {"test_command", p.test_command},
                    {"working_directory", p.working_directory}};
            }

            return json::object();
        },
        payload);
}

// Constructor WITHOUT database
// Used by existing tests and standalone execution modes
JobScheduler::JobScheduler(JobExecutor &e)
    : executor(e),
      database(nullptr)
{
}

// Constructor WITH database
// Used by the API server
JobScheduler::JobScheduler(
    JobExecutor &e,
    Database &db)
    : executor(e),
      database(&db)
{
}

// Submit a new job
shared_ptr<Job> JobScheduler::submit_job(const JobSpec &spec)
{
    auto job = make_shared<Job>(spec);

    {
        lock_guard<mutex> lock(scheduler_mutex);

        // Check for duplicate job ID
        if (jobs.find(spec.id) != jobs.end())
        {
            throw invalid_argument(
                "Duplicate job ID: " + spec.id);
        }

        // Save job in MySQL only if database is available
        if (database != nullptr)
        {
            string job_type = job_type_to_string(spec.type);

            string status = "SUBMITTED";

            int priority = job_priority_to_int(spec.priority);

            string payload = payload_to_json(spec.payload).dump();

            database->insert_job(
                spec.id,
                job_type,
                status,
                priority,
                payload,
                spec.max_attempts);
        }

        // Register job in in-memory scheduler
        jobs.emplace(spec.id, job);
    }

    try
    {
        // Submit job to existing execution pipeline
        executor.submit(job);
    }

    catch (const exception &e)
    {
        {
            lock_guard<mutex> lock(scheduler_mutex);
            jobs.erase(spec.id);
        }

        // Preserve the job record in MySQL.
        // Mark it FAILED because the executor rejected submission.
        if (database != nullptr)
        {
            try
            {
                JobExecutionResult result;

                result.exit_code = 1;
                result.error = string("Job submission failed: ") + e.what();

                database->update_job_finished(
                    spec.id,
                    "FAILED",
                    &result);
            }
            catch (const exception &db_error)
            {
                cerr << "Could not update failed job submission in MySQL: "
                     << db_error.what() << "\n";
            }
        }

        throw;
    }
    catch (...)
    {
        {
            lock_guard<mutex> lock(scheduler_mutex);
            jobs.erase(spec.id);
        }

        if (database != nullptr)
        {
            try
            {
                JobExecutionResult result;

                result.exit_code = 1;
                result.error = "Job submission failed due to an unknown error";

                database->update_job_finished(
                    spec.id,
                    "FAILED",
                    &result);
            }
            catch (...)
            {
                // Preserve the original exception.
            }
        }

        throw;
    }

    return job;
}

// Retrieve a job using its ID
shared_ptr<Job> JobScheduler::get_job(const string &id) const
{
    lock_guard<mutex> lock(scheduler_mutex);

    auto it = jobs.find(id);

    if (it == jobs.end())
        return nullptr;

    return it->second;
}

// Retrieve all registered jobs
vector<shared_ptr<Job>> JobScheduler::get_all_jobs() const
{
    lock_guard<mutex> lock(scheduler_mutex);

    vector<shared_ptr<Job>> result;

    for (const auto &entry : jobs)
    {
        result.push_back(entry.second);
    }

    return result;
}

// ==========================================
// RETRIEVE ONE JOB FROM MYSQL HISTORY
// ==========================================

optional<PersistedJob> JobScheduler::get_historical_job(
    const string &id)
{
    if (database == nullptr)
    {
        throw runtime_error(
            "Historical job retrieval requires a database connection");
    }

    return database->get_job(id);
}

// ==========================================
// RETRIEVE ALL JOBS FROM MYSQL HISTORY
// ==========================================

vector<PersistedJob> JobScheduler::get_job_history()
{
    if (database == nullptr)
    {
        throw runtime_error(
            "Historical job retrieval requires a database connection");
    }

    return database->get_all_jobs();
}

// Cancel a job
bool JobScheduler::cancel_job(const string &id)
{
    auto job = get_job(id);

    if (!job)
        return false;

    return executor.cancel_job(id);
}

// Wait until jobs are completed
void JobScheduler::wait_idle()
{
    executor.wait_idle();
}

// Shut down the executor
void JobScheduler::shutdown()
{
    executor.shutdown();
}
