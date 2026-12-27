
#include "worker/worker_pool.h"
#include "worker/job_runner.h"

#include <stdexcept>
#include <iostream>

using namespace std;

// ==========================================
// CONSTRUCTOR
// ==========================================

WorkerPool::WorkerPool(JobQueue &q, size_t worker_count, Database *db)
    : queue(q), database(db)
{
    if (worker_count == 0)
    {
        throw invalid_argument("Worker count must be greater than zero");
    }

    try
    {
        for (size_t i = 0; i < worker_count; i++)
        {
            workers.emplace_back(
                &WorkerPool::worker_loop,
                this,
                i + 1);
        }
    }
    catch (...)
    {
        {
            lock_guard<mutex> lock(pool_mutex);
            stopping = true;
        }

        job_available.notify_all();

        for (auto &worker : workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }

        throw;
    }
}

// ==========================================
// DESTRUCTOR
// ==========================================

WorkerPool::~WorkerPool()
{
    shutdown();
}

// ==========================================
// SUBMIT JOB
// ==========================================

void WorkerPool::submit(shared_ptr<Job> job)
{
    {
        lock_guard<mutex> lock(pool_mutex);

        if (stopping)
        {
            throw logic_error("Cannot submit jobs to a stopped pool");
        }

        queue.push(job);
    }

    job_available.notify_one();
}

// ==========================================
// WAIT UNTIL IDLE
// ==========================================

void WorkerPool::wait_idle()
{
    unique_lock<mutex> lock(pool_mutex);

    all_jobs_completed.wait(lock, [this]()
                            { return queue.empty() && active_workers == 0; });
}

// ==========================================
// WORKER LOOP
// ==========================================

void WorkerPool::worker_loop(size_t worker_number)
{
    string worker_id = "worker-" + to_string(worker_number);

    while (true)
    {
        shared_ptr<Job> job;

        {
            unique_lock<mutex> lock(pool_mutex);

            job_available.wait(lock, [this]()
                               { return stopping || !queue.empty(); });

            if (stopping && queue.empty())
            {
                return;
            }

            job = queue.try_pop();

            if (!job)
            {
                continue;
            }

            active_workers++;
        }

        // Helper: persist only states that represent a completed attempt
        // or a terminal job state.
        auto persist_job_state = [&](const JobExecutionResult *result)
        {
            if (database == nullptr)
            {
                return;
            }

            string status;

            switch (job->get_status())
            {
            case JobStatus::RETRYING:
                status = "RETRYING";
                break;

            case JobStatus::SUCCEEDED:
                status = "SUCCEEDED";
                break;

            case JobStatus::FAILED:
                status = "FAILED";
                break;

            case JobStatus::CANCELLED:
                status = "CANCELLED";
                break;

            default:
                // Do not overwrite the database with an incorrect state.
                return;
            }

            try
            {
                // Database handles its own mutex internally.
                database->update_job_finished(
                    job->get_spec().id,
                    status,
                    result);
            }
            catch (const exception &e)
            {
                cerr << "Database update error for job "
                     << job->get_spec().id
                     << ": " << e.what() << "\n";
            }
        };

        // ==========================================
        // SKIP CANCELLED JOBS
        // ==========================================

        if (job->get_status() == JobStatus::CANCELLED)
        {
            persist_job_state(nullptr);

            {
                lock_guard<mutex> lock(pool_mutex);
                active_workers--;
            }

            all_jobs_completed.notify_all();
            continue;
        }

        cout << worker_id << " picked up job "
             << job->get_spec().id << "\n";

        try
        {
            // ----------------------------------
            // 1. MARK JOB AS RUNNING
            // ----------------------------------

            job->mark_running(worker_id);

            if (database != nullptr)
            {
                try
                {
                    database->update_job_running(
                        job->get_spec().id,
                        worker_id,
                        job->get_attempt_count());
                }
                catch (const exception &e)
                {
                    cerr << "Database update error for job "
                         << job->get_spec().id
                         << ": " << e.what() << "\n";
                }
            }

            // ----------------------------------
            // 2. EXECUTE JOB
            // ----------------------------------

            JobExecutionResult result = execute_job(*job);

            // ----------------------------------
            // 3. CHECK EXECUTION RESULT
            // ----------------------------------

            if (result.exit_code == 0)
            {
                job->mark_succeeded(result);

                cout << worker_id << " completed job "
                     << job->get_spec().id
                     << " | Result: "
                     << result.numeric_result.value_or(0) << "\n";
            }
            else
            {
                if (result.error.empty())
                {
                    result.error =
                        "Job execution failed with exit code " +
                        to_string(result.exit_code);
                }

                job->mark_failed(result);

                cout << worker_id << " failed job "
                     << job->get_spec().id
                     << " | " << result.error << "\n";
            }

            // ----------------------------------
            // 4. SAVE RESULT / STATUS TO MYSQL
            // ----------------------------------

            // Save numeric results in output if normal output is empty.
            if (result.output.empty() && result.numeric_result.has_value())
            {
                result.output = to_string(*result.numeric_result);
            }

            persist_job_state(&result);
        }
        catch (const exception &e)
        {
            if (job->get_status() == JobStatus::RUNNING)
            {
                JobExecutionResult result;

                result.exit_code = 1;
                result.error = e.what();

                job->mark_failed(result);
            }

            cout << worker_id << " failed job "
                 << job->get_spec().id
                 << " | " << e.what() << "\n";

            // Retrieve the result stored inside the Job.
            // This also handles the case where mark_failed()
            // moved the job to RETRYING.
            auto job_result = job->get_result();

            persist_job_state(
                job_result ? &job_result.value() : nullptr);
        }
        catch (...)
        {
            if (job->get_status() == JobStatus::RUNNING)
            {
                JobExecutionResult result;

                result.exit_code = 1;
                result.error = "Unknown execution error";

                job->mark_failed(result);
            }

            cerr << worker_id
                 << " encountered an unknown error\n";

            // Retrieve the result stored inside the Job.
            auto job_result = job->get_result();

            persist_job_state(
                job_result ? &job_result.value() : nullptr);
        }

        // ----------------------------------
        // 5. REQUEUE IF RETRYING
        // ----------------------------------

        if (job->get_status() == JobStatus::RETRYING)
        {
            {
                lock_guard<mutex> lock(pool_mutex);
                queue.push(job);
            }

            job_available.notify_one();
        }

        // ----------------------------------
        // 6. MARK WORKER AS IDLE
        // ----------------------------------

        {
            lock_guard<mutex> lock(pool_mutex);
            active_workers--;
        }

        all_jobs_completed.notify_all();
    }
}

// ==========================================
// EXECUTE JOB
// ==========================================

JobExecutionResult WorkerPool::execute_job(const Job &job)
{
    return ::run_job(
        job.get_spec().type,
        job.get_spec().payload);
}

// ==========================================
// SHUTDOWN
// ==========================================

void WorkerPool::shutdown()
{
    {
        lock_guard<mutex> lock(pool_mutex);

        if (stopping)
        {
            return;
        }

        stopping = true;
    }

    job_available.notify_all();

    for (auto &worker : workers)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }

    workers.clear();
}

// ==========================================
// CANCEL JOB
// ==========================================

bool WorkerPool::cancel_job(const string &job_id)
{
    return queue.cancel_job(job_id);
}
