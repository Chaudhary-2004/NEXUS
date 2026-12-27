
#ifndef WORKER_POOL_H
#define WORKER_POOL_H

#include "queue/job_queue.h"
#include "worker/job_executor.h"
#include "database/database.h"

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>
#include <vector>
#include <string>
#include <memory>

class WorkerPool : public JobExecutor
{
private:
    JobQueue &queue;

    Database *database = nullptr;

    // Protects worker pool state
    std::mutex pool_mutex;

    std::condition_variable job_available;
    std::condition_variable all_jobs_completed;

    bool stopping = false;
    size_t active_workers = 0;

    std::vector<std::thread> workers;

    void worker_loop(size_t worker_number);

    JobExecutionResult execute_job(const Job &job);

public:
    WorkerPool(
        JobQueue &queue,
        size_t worker_count,
        Database *db = nullptr
    );

    ~WorkerPool();

    WorkerPool(const WorkerPool &) = delete;
    WorkerPool &operator=(const WorkerPool &) = delete;

    void submit(std::shared_ptr<Job> job) override;

    void wait_idle() override;

    bool cancel_job(const std::string &job_id) override;

    void shutdown() override;
};

#endif
