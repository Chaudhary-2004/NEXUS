
#ifndef JOB_SCHEDULER_H
#define JOB_SCHEDULER_H

#include "worker/job_executor.h"

#include <unordered_map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class JobScheduler
{
private:
    JobExecutor& executor;

    std::unordered_map<std::string, std::shared_ptr<Job>> jobs;

    mutable std::mutex scheduler_mutex;

public:
    explicit JobScheduler(JobExecutor& executor);

    std::shared_ptr<Job> submit_job(const JobSpec& spec);

    std::shared_ptr<Job> get_job(const std::string& id) const;
    bool cancel_job(const std::string& id);
    std::vector<std::shared_ptr<Job>> get_all_jobs() const;
    void wait_idle();
    void shutdown();
};

#endif
