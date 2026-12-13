#ifndef PROCESS_POOL_H
#define PROCESS_POOL_H

#include "worker/job_executor.h"
#include "queue/job_queue.h"

#include <vector>
#include <memory>
#include <cstddef>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <sys/types.h>

constexpr size_t MAX_JOB_ID = 128;
constexpr size_t MAX_ERROR_SIZE = 256;
constexpr size_t MAX_OUTPUT_SIZE = 1024;

constexpr size_t MAX_EXECUTABLE_PATH = 512;
constexpr size_t MAX_EXECUTABLE_ARGS = 16;
constexpr size_t MAX_EXECUTABLE_ARG_SIZE = 256;

constexpr int PROCESS_STOP = 0;
constexpr int PROCESS_EXECUTE = 1;

constexpr size_t MAX_WORKING_DIRECTORY = 512;

struct ProcessJobMessage
{
    int command;
    int job_type;
    int attempt_count;

    char job_id[MAX_JOB_ID];

    // SUM_RANGE payload
    long long start;
    long long end;

    // Generic executable command
    char executable_path[MAX_EXECUTABLE_PATH];

    int argument_count;
    char arguments[MAX_EXECUTABLE_ARGS][MAX_EXECUTABLE_ARG_SIZE];

    char working_directory[MAX_WORKING_DIRECTORY];
};



struct ProcessResultMessage
{
    int success;
    int exit_code;
    int has_numeric_result;

    char job_id[MAX_JOB_ID];

    long long numeric_result;

    char output[MAX_OUTPUT_SIZE];
    char error[MAX_ERROR_SIZE];
};


struct ProcessWorker
{
    pid_t pid = -1;
    int write_fd = -1;
    int read_fd = -1;
    bool busy = false;
    std::shared_ptr<Job> current_job;
};

class ProcessPool : public JobExecutor
{
private:
    JobQueue &queue;
    std::vector<ProcessWorker> workers;

    std::thread manager_thread;
    void monitor_workers();
    bool restart_worker(size_t index);
    std::mutex pool_mutex;
    std::condition_variable job_available;
    std::condition_variable all_jobs_completed;

    bool stopping = false;

    size_t active_jobs = 0;
    size_t outstanding_jobs = 0;

    void manager_loop();
    void worker_process(int read_fd, int write_fd);

    void start_workers(size_t worker_count);
    void stop_workers();

    void dispatch_jobs();
    void collect_results();

public:
    ProcessPool(JobQueue &queue, size_t worker_count);
    ~ProcessPool();

    ProcessPool(const ProcessPool &) = delete;
    ProcessPool &operator=(const ProcessPool &) = delete;

    void submit(std::shared_ptr<Job> job) override;
    void wait_idle() override;
    void shutdown() override;
    bool cancel_job(const std::string& job_id) override;
};

#endif