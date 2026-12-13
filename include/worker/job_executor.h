#ifndef JOB_EXECUTOR_H
#define JOB_EXECUTOR_H

#include "core/job.h"

#include <memory>

class JobExecutor
{
public:
    virtual ~JobExecutor() = default;

    virtual void submit(std::shared_ptr<Job> job) = 0;
    virtual bool cancel_job(const std::string& job_id) = 0;
    virtual void wait_idle() = 0;
    virtual void shutdown() = 0;
};

#endif