#include "core/job.h"
#include <stdexcept>

void Job::mark_queued()
{
    if (status != JobStatus::SUBMITTED &&
        status != JobStatus::RETRYING)
    {
        throw std::logic_error("Invalid transition to QUEUED");
    }

    status = JobStatus::QUEUED;
}

void Job::mark_running(const string &worker)
{
    if (worker.empty())
    {
        throw std::invalid_argument("Worker ID cannot be empty");
    }

    if (status != JobStatus::QUEUED)
    {
        throw std::logic_error("Only QUEUED jobs can run");
    }

    if (attempt_count >= spec.max_attempts)
    {
        throw std::logic_error("Maximum attempts exceeded");
    }
    error.clear();
    status = JobStatus::RUNNING;
    worker_id = worker;
    attempt_count++;

    started_at = chrono::system_clock::now();
}

void Job::mark_succeeded(long long value)
{
    if (status != JobStatus::RUNNING)
    {
        throw std::logic_error("Only RUNNING jobs can succeed");
    }

    result = value;
    error.clear();
    worker_id.clear();
    status = JobStatus::SUCCEEDED;
    finished_at = chrono::system_clock::now();
}

void Job::mark_failed(const string &message)
{
    if (status != JobStatus::RUNNING)
    {
        throw std::logic_error("Only RUNNING jobs can fail");
    }

    error = message;
    worker_id.clear();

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

void Job::mark_cancelled()
{
    if (status != JobStatus::SUBMITTED &&
        status != JobStatus::QUEUED)
    {
        throw std::logic_error("Job cannot be cancelled in current state");
    }

    status = JobStatus::CANCELLED;
    finished_at = chrono::system_clock::now();
}

Job::Job(const JobSpec &s)
    : spec(s),
      status(JobStatus::SUBMITTED),
      attempt_count(0),
      created_at(std::chrono::system_clock::now())
{

    if (spec.max_attempts <= 0)
    {
        throw std::invalid_argument("max_attempts must be positive");
    }

    if (spec.type == JobType::SUM_RANGE)
    {
        const auto &p = std::get<SumPayload>(spec.payload);

        if (p.start > p.end)
        {
            throw std::invalid_argument("Invalid sum range");
        }
    }
}

const JobSpec &Job::get_spec() const
{
    return spec;
}

JobStatus Job::get_status() const
{
    return status;
}

int Job::get_attempt_count() const
{
    return attempt_count;
}

const optional<long long> &Job::get_result() const
{
    return result;
}

const string &Job::get_error() const
{
    return error;
}

const string &Job::get_worker_id() const
{
    return worker_id;
}