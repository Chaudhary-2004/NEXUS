
#ifndef JOB_SCHEDULER_H
#define JOB_SCHEDULER_H

#include "worker/job_executor.h"
#include "database/database.h"

#include <unordered_map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <optional>

class JobScheduler
{
private:

    // Executor responsible for executing jobs
    JobExecutor& executor;

    // Optional database connection
    Database* database = nullptr;

    // Stores currently registered jobs in memory
    std::unordered_map<std::string, std::shared_ptr<Job>> jobs;

    // Protects the jobs map from concurrent access
    mutable std::mutex scheduler_mutex;

public:

    // Constructor without database
    explicit JobScheduler(JobExecutor& executor);

    // Constructor with database
    JobScheduler(
        JobExecutor& executor,
        Database& database
    );

    // Submit a new job
    std::shared_ptr<Job> submit_job(const JobSpec& spec);

    // Retrieve a live job from memory
    std::shared_ptr<Job> get_job(const std::string& id) const;

    // Retrieve all live jobs from memory
    std::vector<std::shared_ptr<Job>> get_all_jobs() const;

    // Retrieve one job from persistent MySQL history
    std::optional<PersistedJob> get_historical_job(
        const std::string& id
    );

    // Retrieve all jobs from persistent MySQL history
    std::vector<PersistedJob> get_job_history();

    // Cancel a job
    bool cancel_job(const std::string& id);

    // Wait until all jobs are completed
    void wait_idle();

    // Shut down the executor
    void shutdown();
};

#endif
