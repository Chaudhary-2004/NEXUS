#include "queue/job_queue.h"
#include <stdexcept>
#include <cstddef>
using namespace std;
bool JobComparator::operator()(const QueueEntry &a,
                               const QueueEntry &b) const
{
    if (a.job->get_spec().priority != b.job->get_spec().priority)
    {
        return static_cast<int>(a.job->get_spec().priority) < static_cast<int>(b.job->get_spec().priority);
    }

    return a.sequence > b.sequence;
}

void JobQueue::push(std::shared_ptr<Job> job)
{
    if (!job)
    {
        throw invalid_argument("Cannot enqueue a null job");
    }

    std::lock_guard<std::mutex> lock(queue_mutex);

    JobStatus status = job->get_status();

    if (status != JobStatus::SUBMITTED &&
        status != JobStatus::RETRYING)
    {
        throw logic_error("Only SUBMITTED or RETRYING jobs can be queued");
    }

    job->mark_queued();

    QueueEntry entry;
    entry.job = job;
    entry.sequence = next_sequence++;

    jobs.push(entry);
}

shared_ptr<Job> JobQueue::try_pop()
{
    lock_guard<mutex> lock(queue_mutex);

    if (jobs.empty())
    {
        return nullptr;
    }

    shared_ptr<Job> job = jobs.top().job;

    jobs.pop();

    return job;
}

bool JobQueue::cancel_job(const string &job_id)
{
    lock_guard<mutex> lock(queue_mutex);

    auto temp = jobs;

    while (!temp.empty())
    {
        shared_ptr<Job> job = temp.top().job;
        temp.pop();

        if (job->get_spec().id == job_id)
        {
            if (job->get_status() != JobStatus::QUEUED)
            {
                return false;
            }

            job->mark_cancelled();
            return true;
        }
    }

    return false;
}

size_t JobQueue::size() const
{
    lock_guard<mutex> lock(queue_mutex);
    return jobs.size();
}

bool JobQueue::empty() const
{
    lock_guard<mutex> lock(queue_mutex);
    return jobs.empty();
}