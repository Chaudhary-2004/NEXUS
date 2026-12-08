#include "worker/worker_pool.h"

#include <stdexcept>
#include <iostream>
#include <variant>

using namespace std;

WorkerPool::WorkerPool(JobQueue& q, size_t worker_count)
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
                i + 1
            );
        }
    }
    catch (...)
    {
        {
            lock_guard<mutex> lock(pool_mutex);
            stopping = true;
        }

        job_available.notify_all();

        for (auto& worker : workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }

        throw;
    }
}

WorkerPool::~WorkerPool()
{
    shutdown();
}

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

void WorkerPool::wait_idle()
{
    unique_lock<mutex> lock(pool_mutex);

    all_jobs_completed.wait(lock, [this]()
    {
        return queue.empty() && active_workers == 0;
    });
}

void WorkerPool::worker_loop(size_t worker_number)
{
    string worker_id = "worker-" + to_string(worker_number);

    while (true)
    {
        shared_ptr<Job> job;

        {
            unique_lock<mutex> lock(pool_mutex);

            job_available.wait(lock, [this]()
            {
                return stopping || !queue.empty();
            });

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

        cout << worker_id << " picked up job "
             << job->get_spec().id << "\n";

        try
        {
            job->mark_running(worker_id);

            long long result = execute_job(*job);

            job->mark_succeeded(result);

            cout << worker_id << " completed job "
                 << job->get_spec().id
                 << " | Result: " << result << "\n";
        }
        catch (const exception& e)
        {
            if (job->get_status() == JobStatus::RUNNING)
            {
                job->mark_failed(e.what());
            }

            cout << worker_id << " failed job "
                 << job->get_spec().id
                 << " | " << e.what() << "\n";
        }
        catch (...)
        {
            if (job->get_status() == JobStatus::RUNNING)
            {
                job->mark_failed("Unknown execution error");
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

long long WorkerPool::execute_job(const Job& job)
{
    switch (job.get_spec().type)
    {
        case JobType::SUM_RANGE:
        {
            const SumPayload& p =
                get<SumPayload>(job.get_spec().payload);

            long long result = 0;

            for (long long i = p.start; ; i++)
            {
                result += i;

                if (i == p.end)
                {
                    break;
                }
            }

            return result;
        }
    }

    throw runtime_error("Unsupported job type");
}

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

    for (auto& worker : workers)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }

    workers.clear();
}