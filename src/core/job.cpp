
#include "core/job.h"

#include <stdexcept>
#include <mutex>

using namespace std;

// =========================================
// CONSTRUCTOR
// =========================================

Job::Job(const JobSpec &s)
    : spec(s),
      status(JobStatus::SUBMITTED),
      attempt_count(0),
      created_at(chrono::system_clock::now())
{
    if (spec.max_attempts <= 0)
    {
        throw invalid_argument("Maximum attempts must be positive");
    }

    switch (spec.type)
    {
    case JobType::SUM_RANGE:
    {
        if (!holds_alternative<SumPayload>(spec.payload))
            throw invalid_argument("Invalid payload for SUM_RANGE");

        const auto &p = get<SumPayload>(spec.payload);

        if (p.start > p.end)
            throw invalid_argument("Start cannot be greater than end");

        break;
    }

    case JobType::PYTHON_SCRIPT:
        if (!holds_alternative<PythonPayload>(spec.payload))
            throw invalid_argument("Invalid payload for PYTHON_SCRIPT");
        break;

    case JobType::ML_TRAINING:
        if (!holds_alternative<MLTrainingPayload>(spec.payload))
            throw invalid_argument("Invalid payload for ML_TRAINING");
        break;

    case JobType::ML_INFERENCE:
        if (!holds_alternative<MLInferencePayload>(spec.payload))
            throw invalid_argument("Invalid payload for ML_INFERENCE");
        break;

    case JobType::DATA_PROCESSING:
        if (!holds_alternative<DataProcessingPayload>(spec.payload))
            throw invalid_argument("Invalid payload for DATA_PROCESSING");
        break;

    case JobType::NATIVE_EXECUTABLE:
        if (!holds_alternative<NativeExecutablePayload>(spec.payload))
            throw invalid_argument("Invalid payload for NATIVE_EXECUTABLE");
        break;

    case JobType::CODE_COMPILATION:
        if (!holds_alternative<CompilationPayload>(spec.payload))
            throw invalid_argument("Invalid payload for CODE_COMPILATION");
        break;

    case JobType::AUTOMATED_TESTING:
        if (!holds_alternative<TestingPayload>(spec.payload))
            throw invalid_argument("Invalid payload for AUTOMATED_TESTING");
        break;
    }
}

// =========================================
// GETTERS
// =========================================

const JobSpec &Job::get_spec() const
{
    return spec;
}

JobStatus Job::get_status() const
{
    lock_guard<mutex> lock(job_mutex);
    return status;
}

int Job::get_attempt_count() const
{
    lock_guard<mutex> lock(job_mutex);
    return attempt_count;
}

optional<JobExecutionResult> Job::get_result() const
{
    lock_guard<mutex> lock(job_mutex);
    return result;
}

string Job::get_error() const
{
    lock_guard<mutex> lock(job_mutex);
    return error;
}

string Job::get_worker_id() const
{
    lock_guard<mutex> lock(job_mutex);
    return worker_id;
}

// =========================================
// TIMESTAMP GETTERS
// =========================================

chrono::system_clock::time_point Job::get_created_at() const
{
    lock_guard<mutex> lock(job_mutex);
    return created_at;
}

optional<chrono::system_clock::time_point>
Job::get_started_at() const
{
    lock_guard<mutex> lock(job_mutex);
    return started_at;
}

optional<chrono::system_clock::time_point>
Job::get_finished_at() const
{
    lock_guard<mutex> lock(job_mutex);
    return finished_at;
}

// =========================================
// MARK QUEUED
// =========================================

void Job::mark_queued()
{
    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::SUBMITTED &&
        status != JobStatus::RETRYING)
    {
        throw logic_error("Invalid transition to QUEUED");
    }

    status = JobStatus::QUEUED;
}

// =========================================
// MARK RUNNING
// =========================================

void Job::mark_running(const string &worker)
{
    if (worker.empty())
    {
        throw invalid_argument("Worker ID cannot be empty");
    }

    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::QUEUED)
    {
        throw logic_error("Only QUEUED jobs can run");
    }

    if (attempt_count >= spec.max_attempts)
    {
        throw logic_error("Maximum attempts exceeded");
    }

    error.clear();
    result.reset();

    status = JobStatus::RUNNING;
    worker_id = worker;
    attempt_count++;

    // Preserve the first execution start time across retries.
    if (!started_at.has_value())
    {
        started_at = chrono::system_clock::now();
    }
}

// =========================================
// MARK SUCCEEDED
// =========================================

void Job::mark_succeeded(long long value)
{
    JobExecutionResult r;
    r.numeric_result = value;

    mark_succeeded(r);
}

void Job::mark_succeeded(const JobExecutionResult &r)
{
    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::RUNNING)
    {
        throw logic_error("Only RUNNING jobs can succeed");
    }

    result = r;
    error.clear();
    status = JobStatus::SUCCEEDED;
    finished_at = chrono::system_clock::now();
}

// =========================================
// MARK FAILED
// =========================================

void Job::mark_failed(const string &message)
{
    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::RUNNING)
    {
        throw logic_error("Only RUNNING jobs can fail");
    }

    error = message;

    if (attempt_count < spec.max_attempts)
    {
        status = JobStatus::RETRYING;
    }
    else
    {
        status = JobStatus::FAILED;
        finished_at = chrono::system_clock::now();
    }
}

void Job::mark_failed(const JobExecutionResult &r)
{
    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::RUNNING)
    {
        throw logic_error("Only RUNNING jobs can fail");
    }

    result = r;
    error = r.error;

    if (attempt_count < spec.max_attempts)
    {
        status = JobStatus::RETRYING;
    }
    else
    {
        status = JobStatus::FAILED;
        finished_at = chrono::system_clock::now();
    }
}

// =========================================
// MARK CANCELLED
// =========================================

void Job::mark_cancelled()
{
    lock_guard<mutex> lock(job_mutex);

    if (status != JobStatus::SUBMITTED &&
        status != JobStatus::QUEUED)
    {
        throw logic_error("Job cannot be cancelled in current state");
    }

    status = JobStatus::CANCELLED;
    finished_at = chrono::system_clock::now();
}
