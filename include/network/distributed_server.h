
#ifndef DISTRIBUTED_SERVER_H
#define DISTRIBUTED_SERVER_H

#include "network/tcp_server.h"
#include "network/protocol.h"
#include "core/job.h"
#include "worker/job_executor.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>

class DistributedServer : public JobExecutor
{
private:
    TCPServer server;

    std::atomic<bool> running{false};

    std::thread accept_thread;

    std::unordered_map<std::string, int> workers;

    std::vector<std::thread> worker_threads;

    std::mutex workers_mutex;

    void accept_loop();

    void handle_worker(int client_fd);

    std::unordered_map<std::string, std::shared_ptr<Job>> active_jobs;

    std::mutex jobs_mutex;

    std::condition_variable jobs_cv;

public:
    explicit DistributedServer(uint16_t port);

    ~DistributedServer();

    DistributedServer(const DistributedServer&) = delete;
    DistributedServer& operator=(const DistributedServer&) = delete;

    void start();

    void stop();

    size_t get_worker_count();

    // JobExecutor interface
    void submit(std::shared_ptr<Job> job) override;

    void wait_idle() override;

    void shutdown() override;
    bool cancel_job(const std::string& job_id) override;
    // Direct dispatch to a specific remote worker
    void dispatch_job(
        const std::string& worker_id,
        const std::shared_ptr<Job>& job
    );
};

#endif
