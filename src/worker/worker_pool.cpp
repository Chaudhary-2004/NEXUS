
#include "worker/worker_pool.h"
#include "worker/job_runner.h"

#include <stdexcept>
#include <iostream>

using namespace std;

// ==========================================
// CONSTRUCTOR
// ==========================================

WorkerPool::WorkerPool(JobQueue &q, size_t worker_count)
    : queue(q)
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

        // Skip cancelled jobs
        if (job->get_status() == JobStatus::CANCELLED)
        {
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
            job->mark_running(worker_id);

            JobExecutionResult result = execute_job(*job);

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
        }

        if (job->get_status() == JobStatus::RETRYING)
        {
            {
                lock_guard<mutex> lock(pool_mutex);
                queue.push(job);
            }

            job_available.notify_one();
        }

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

bool WorkerPool::cancel_job(const string &job_id)
{
    return queue.cancel_job(job_id);
}
