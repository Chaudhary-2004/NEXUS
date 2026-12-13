
#include "scheduler/job_scheduler.h"

#include <stdexcept>

using namespace std;

JobScheduler::JobScheduler(JobExecutor& e)
    : executor(e)
{
}

// Submit a new job
shared_ptr<Job> JobScheduler::submit_job(const JobSpec& spec)
{
    auto job = make_shared<Job>(spec);

    {
        lock_guard<mutex> lock(scheduler_mutex);

        if (jobs.find(spec.id) != jobs.end())
        {
            throw invalid_argument("Duplicate job ID: " + spec.id);
        }

        jobs.emplace(spec.id, job);
    }

    try
    {
        executor.submit(job);
    }
    catch (...)
    {
        lock_guard<mutex> lock(scheduler_mutex);
        jobs.erase(spec.id);
        throw;
    }

    return job;
}

// Retrieve a job using its ID
shared_ptr<Job> JobScheduler::get_job(const string& id) const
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

    for (const auto& entry : jobs)
        result.push_back(entry.second);

    return result;
}

bool JobScheduler::cancel_job(const string& id)
{
    auto job = get_job(id);

    if (!job)
        return false;

    return executor.cancel_job(id);
}

void JobScheduler::wait_idle()
{
    executor.wait_idle();
}

void JobScheduler::shutdown()
{
    executor.shutdown();
}