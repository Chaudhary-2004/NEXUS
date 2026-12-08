
#include "worker/process_pool.h"

#include <iostream>
#include <stdexcept>
#include <cstring>
#include <cerrno>
#include <climits>
#include <string>
#include <chrono>

#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <poll.h>
#include <signal.h>

// ==================================================
// Helper functions
// ==================================================

static bool read_full(int fd, void *buffer, size_t size)
{
    char *ptr = static_cast<char *>(buffer);
    size_t total = 0;

    while (total < size)
    {
        ssize_t n = read(fd, ptr + total, size - total);

        if (n == 0)
            return false;

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return false;
        }

        total += static_cast<size_t>(n);
    }

    return true;
}

static bool write_full(int fd, const void *buffer, size_t size)
{
    const char *ptr = static_cast<const char *>(buffer);
    size_t total = 0;

    while (total < size)
    {
        ssize_t n = write(fd, ptr + total, size - total);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return false;
        }

        if (n == 0)
            return false;

        total += static_cast<size_t>(n);
    }

    return true;
}

static bool has_null_terminator(const char *str, size_t size)
{
    return std::memchr(str, '\0', size) != nullptr;
}

static std::string bounded_string(const char *str, size_t size)
{
    const char *end = static_cast<const char *>(
        std::memchr(str, '\0', size));

    if (end == nullptr)
        return {};

    return std::string(str, end);
}

// ==================================================
// Constructor
// ==================================================

ProcessPool::ProcessPool(JobQueue &q, size_t worker_count)
    : queue(q)
{
    if (worker_count == 0)
        throw std::invalid_argument(
            "Worker count cannot be zero");

    // Ignore SIGPIPE so a broken worker pipe
    // does not terminate the coordinator.
    struct sigaction action{};

    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;

    if (sigaction(SIGPIPE, &action, nullptr) == -1)
        throw std::runtime_error(
            "Failed to ignore SIGPIPE");

    // Create initial processes before manager thread.
    start_workers(worker_count);

    try
    {
        manager_thread =
            std::thread(&ProcessPool::manager_loop, this);
    }
    catch (...)
    {
        stop_workers();
        throw;
    }
}

// ==================================================
// Destructor
// ==================================================

ProcessPool::~ProcessPool()
{
    shutdown();
}

// ==================================================
// Start initial workers
// ==================================================

void ProcessPool::start_workers(size_t worker_count)
{
    workers.reserve(worker_count);

    try
    {
        for (size_t i = 0; i < worker_count; i++)
        {
            int to_child[2];
            int from_child[2];

            if (pipe(to_child) == -1)
                throw std::runtime_error(
                    "Failed to create input pipe");

            if (pipe(from_child) == -1)
            {
                close(to_child[0]);
                close(to_child[1]);

                throw std::runtime_error(
                    "Failed to create output pipe");
            }

            pid_t pid = fork();

            if (pid < 0)
            {
                close(to_child[0]);
                close(to_child[1]);
                close(from_child[0]);
                close(from_child[1]);

                throw std::runtime_error("fork() failed");
            }

            if (pid == 0)
            {
                // Child process.

                close(to_child[1]);
                close(from_child[0]);

                // Close descriptors inherited from
                // previously created workers.
                for (const auto &worker : workers)
                {
                    if (worker.write_fd != -1)
                        close(worker.write_fd);

                    if (worker.read_fd != -1)
                        close(worker.read_fd);
                }

                worker_process(to_child[0], from_child[1]);

                close(to_child[0]);
                close(from_child[1]);

                _exit(0);
            }

            // Coordinator process.

            close(to_child[0]);
            close(from_child[1]);

            ProcessWorker worker;

            worker.pid = pid;
            worker.write_fd = to_child[1];
            worker.read_fd = from_child[0];

            workers.push_back(worker);

            std::cout << "Started worker process with PID: "
                      << pid << '\n';
        }
    }
    catch (...)
    {
        stop_workers();
        throw;
    }
}

// ==================================================
// Worker process
// ==================================================

void ProcessPool::worker_process(int read_fd, int write_fd)
{
    while (true)
    {
        ProcessJobMessage msg{};

        if (!read_full(read_fd, &msg, sizeof(msg)))
            break;

        if (msg.command == PROCESS_STOP)
            break;

        if (msg.command != PROCESS_EXECUTE)
            break;

        if (!has_null_terminator(msg.job_id, MAX_JOB_ID))
            break;

        if (std::string(msg.job_id) == "crash-test-job" &&
            msg.attempt_count == 1)
        {
            std::cout << "Worker deliberately crashing on first attempt\n";
            std::cout.flush();
            _exit(1);
        }
        ProcessResultMessage result{};

        std::strncpy(
            result.job_id,
            msg.job_id,
            MAX_JOB_ID - 1);

        try
        {
            if (msg.job_type != static_cast<int>(JobType::SUM_RANGE))
                throw std::runtime_error(
                    "Unsupported job type");

            if (msg.start > msg.end)
                throw std::runtime_error(
                    "Invalid SUM_RANGE payload");

            long long sum = 0;

            for (long long i = msg.start;; ++i)
            {
                // Check positive overflow.
                if (i > 0 && sum > LLONG_MAX - i)
                    throw std::overflow_error(
                        "SUM_RANGE overflow");

                // Check negative overflow.
                if (i < 0 && sum < LLONG_MIN - i)
                    throw std::overflow_error(
                        "SUM_RANGE overflow");

                sum += i;

                if (i == msg.end)
                    break;
            }

            result.success = 1;
            result.result = sum;
        }
        catch (const std::exception &e)
        {
            result.success = 0;

            std::strncpy(
                result.error,
                e.what(),
                MAX_ERROR_SIZE - 1);
        }

        if (!write_full(write_fd, &result, sizeof(result)))
            break;
    }
}

// ==================================================
// Submit job
// ==================================================

void ProcessPool::submit(std::shared_ptr<Job> job)
{
    if (!job)
        throw std::invalid_argument(
            "Cannot submit null job");

    {
        std::lock_guard<std::mutex> lock(pool_mutex);

        if (stopping)
            throw std::runtime_error(
                "ProcessPool is shutting down");

        queue.push(job);

        // Count every accepted job.
        ++outstanding_jobs;
    }

    job_available.notify_one();
}

// ==================================================
// Dispatch jobs to idle workers
// ==================================================

void ProcessPool::dispatch_jobs()
{
    for (auto &worker : workers)
    {
        if (worker.busy || worker.pid <= 0)
            continue;

        auto job = queue.try_pop();

        if (!job)
            break;

        const auto &id = job->get_spec().id;

        // Validate job ID before execution.
        if (id.empty() || id.size() >= MAX_JOB_ID)
        {
            job->mark_running("coordinator");
            job->mark_failed("Invalid or excessively long job ID");

            {
                std::lock_guard<std::mutex> lock(pool_mutex);

                if (outstanding_jobs > 0)
                    --outstanding_jobs;
            }

            all_jobs_completed.notify_all();
            continue;
        }

        ProcessJobMessage msg{};

        msg.command = PROCESS_EXECUTE;
        msg.job_type =
            static_cast<int>(job->get_spec().type);

        std::strncpy(
            msg.job_id,
            id.c_str(),
            MAX_JOB_ID - 1);

        if (job->get_spec().type == JobType::SUM_RANGE)
        {
            const auto &payload =
                std::get<SumPayload>(job->get_spec().payload);

            msg.start = payload.start;
            msg.end = payload.end;
        }

        job->mark_running(
            "process-" + std::to_string(worker.pid));

        msg.attempt_count = job->get_attempt_count();

        if (!write_full(worker.write_fd, &msg, sizeof(msg)))
        {
            job->mark_failed(
                "Failed to send job to worker process");

            if (job->get_status() == JobStatus::RETRYING)
            {
                // Keep outstanding count unchanged.
                queue.push(job);
            }
            else
            {
                std::lock_guard<std::mutex> lock(pool_mutex);

                if (outstanding_jobs > 0)
                    --outstanding_jobs;
            }

            all_jobs_completed.notify_all();
            continue;
        }

        worker.current_job = job;
        worker.busy = true;

        {
            std::lock_guard<std::mutex> lock(pool_mutex);
            ++active_jobs;
        }

        std::cout << "Process " << worker.pid
                  << " picked up job " << id << '\n';
    }
}

// ==================================================
// Collect worker results
// ==================================================

void ProcessPool::collect_results()
{
    std::vector<pollfd> fds;
    std::vector<size_t> worker_indices;

    for (size_t i = 0; i < workers.size(); i++)
    {
        if (!workers[i].busy)
            continue;

        pollfd pfd{};

        pfd.fd = workers[i].read_fd;
        pfd.events = POLLIN;

        fds.push_back(pfd);
        worker_indices.push_back(i);
    }

    if (fds.empty())
        return;

    int ready = poll(
        fds.data(),
        fds.size(),
        100);

    if (ready < 0)
    {
        if (errno == EINTR)
            return;

        throw std::runtime_error("poll() failed");
    }

    if (ready == 0)
        return;

    for (size_t i = 0; i < fds.size(); i++)
    {
        if (!(fds[i].revents &
              (POLLIN | POLLHUP | POLLERR)))
            continue;

        auto &worker = workers[worker_indices[i]];

        ProcessResultMessage result{};

        bool received =
            read_full(
                worker.read_fd,
                &result,
                sizeof(result));

        auto job = worker.current_job;

        bool valid_result =
            received &&
            job &&
            has_null_terminator(
                result.job_id,
                MAX_JOB_ID) &&
            bounded_string(
                result.job_id,
                MAX_JOB_ID) == job->get_spec().id &&
            (result.success == 0 || result.success == 1);

        if (job)
        {
            if (valid_result && result.success == 1)
            {
                job->mark_succeeded(result.result);

                {
                    std::lock_guard<std::mutex> lock(pool_mutex);

                    if (outstanding_jobs > 0)
                        --outstanding_jobs;
                }

                std::cout << "Process " << worker.pid
                          << " completed job "
                          << result.job_id
                          << " | Result: "
                          << result.result << '\n';
            }
            else
            {
                std::string error;

                if (!received)
                {
                    error = "Worker process disconnected";
                }
                else if (!valid_result)
                {
                    error = "Invalid result received from worker";
                }
                else
                {
                    error = bounded_string(
                        result.error,
                        MAX_ERROR_SIZE);

                    if (error.empty())
                        error = "Worker reported an unspecified error";
                }

                job->mark_failed(error);

                if (job->get_status() == JobStatus::RETRYING)
                {
                    // Keep outstanding count unchanged.
                    queue.push(job);

                    std::cout << "Requeued job "
                              << job->get_spec().id << '\n';
                }
                else
                {
                    std::lock_guard<std::mutex> lock(pool_mutex);

                    if (outstanding_jobs > 0)
                        --outstanding_jobs;
                }

                std::cerr << "Process " << worker.pid
                          << " failed job "
                          << job->get_spec().id
                          << " | " << error << '\n';
            }
        }

        worker.current_job.reset();
        worker.busy = false;

        {
            std::lock_guard<std::mutex> lock(pool_mutex);

            if (active_jobs > 0)
                --active_jobs;
        }

        all_jobs_completed.notify_all();
    }
}

// ==================================================
// Monitor worker processes
// ==================================================

void ProcessPool::monitor_workers()
{
    for (size_t i = 0; i < workers.size(); i++)
    {
        auto &worker = workers[i];

        if (worker.pid <= 0)
        {
            restart_worker(i);
            continue;
        }

        int status = 0;

        pid_t result = waitpid(
            worker.pid,
            &status,
            WNOHANG);

        if (result == 0)
            continue;

        if (result == -1)
        {
            if (errno == EINTR)
                continue;

            if (errno != ECHILD)
            {
                std::cerr << "waitpid failed for worker "
                          << worker.pid << ": "
                          << std::strerror(errno) << '\n';

                continue;
            }

            // ECHILD means the process is no longer waitable.
        }

        std::cout << "Worker process " << worker.pid
                  << " terminated unexpectedly\n";

        // Recover its assigned job, if any.
        if (worker.busy && worker.current_job)
        {
            auto job = worker.current_job;

            job->mark_failed("Worker process crashed");

            if (job->get_status() == JobStatus::RETRYING)
            {
                queue.push(job);

                std::cout << "Requeued job "
                          << job->get_spec().id << '\n';
            }
            else
            {
                std::lock_guard<std::mutex> lock(pool_mutex);

                if (outstanding_jobs > 0)
                    --outstanding_jobs;
            }

            {
                std::lock_guard<std::mutex> lock(pool_mutex);

                if (active_jobs > 0)
                    --active_jobs;
            }

            worker.current_job.reset();
            worker.busy = false;

            all_jobs_completed.notify_all();
        }

        // Close old communication descriptors.
        if (worker.write_fd != -1)
        {
            close(worker.write_fd);
            worker.write_fd = -1;
        }

        if (worker.read_fd != -1)
        {
            close(worker.read_fd);
            worker.read_fd = -1;
        }

        worker.pid = -1;

        // Create a replacement process.
        if (restart_worker(i))
        {
            std::cout << "Replacement worker created: PID "
                      << workers[i].pid << '\n';
        }
    }
}

// ==================================================
// Restart a dead worker
// ==================================================

bool ProcessPool::restart_worker(size_t index)
{
    if (index >= workers.size())
        return false;

    int to_child[2];
    int from_child[2];

    if (pipe(to_child) == -1)
    {
        std::cerr << "Failed to create replacement input pipe\n";
        return false;
    }

    if (pipe(from_child) == -1)
    {
        close(to_child[0]);
        close(to_child[1]);

        std::cerr << "Failed to create replacement output pipe\n";
        return false;
    }

    pid_t pid = fork();

    if (pid == -1)
    {
        close(to_child[0]);
        close(to_child[1]);
        close(from_child[0]);
        close(from_child[1]);

        std::cerr << "Failed to fork replacement worker\n";
        return false;
    }

    if (pid == 0)
    {
        // Child process.

        close(to_child[1]);
        close(from_child[0]);

        // Close descriptors inherited from other workers.
        for (const auto &worker : workers)
        {
            if (worker.write_fd != -1)
                close(worker.write_fd);

            if (worker.read_fd != -1)
                close(worker.read_fd);
        }

        worker_process(to_child[0], from_child[1]);

        close(to_child[0]);
        close(from_child[1]);

        _exit(0);
    }

    // Parent process.

    close(to_child[0]);
    close(from_child[1]);

    workers[index].pid = pid;
    workers[index].write_fd = to_child[1];
    workers[index].read_fd = from_child[0];
    workers[index].busy = false;
    workers[index].current_job.reset();

    return true;
}

// ==================================================
// Manager thread
// ==================================================

void ProcessPool::manager_loop()
{
    while (true)
    {
        {
            std::lock_guard<std::mutex> lock(pool_mutex);

            if (stopping)
                break;
        }

        try
        {
            dispatch_jobs();
            collect_results();
            monitor_workers();
        }
        catch (const std::exception &e)
        {
            std::cerr << "ProcessPool manager error: "
                      << e.what() << '\n';
        }

        std::unique_lock<std::mutex> lock(pool_mutex);

        if (outstanding_jobs == 0)
            all_jobs_completed.notify_all();

        if (outstanding_jobs == 0)
        {
            job_available.wait_for(
                lock,
                std::chrono::milliseconds(100),
                [this]
                {
                    return stopping || outstanding_jobs > 0;
                });
        }
        else
        {
            // Continue checking worker state and recovery.
            job_available.wait_for(
                lock,
                std::chrono::milliseconds(50),
                [this]
                {
                    return stopping;
                });
        }
    }
}

// ==================================================
// Wait until all submitted jobs finish
// ==================================================

void ProcessPool::wait_idle()
{
    std::unique_lock<std::mutex> lock(pool_mutex);

    all_jobs_completed.wait(
        lock,
        [this]
        {
            return outstanding_jobs == 0;
        });
}

// ==================================================
// Stop child processes
// ==================================================

void ProcessPool::stop_workers()
{
    // Closing input pipes causes idle workers to exit.
    for (auto &worker : workers)
    {
        if (worker.write_fd != -1)
        {
            close(worker.write_fd);
            worker.write_fd = -1;
        }
    }

    // Close result pipes.
    for (auto &worker : workers)
    {
        if (worker.read_fd != -1)
        {
            close(worker.read_fd);
            worker.read_fd = -1;
        }
    }

    // Reap remaining child processes.
    for (auto &worker : workers)
    {
        if (worker.pid <= 0)
            continue;

        int status = 0;
        pid_t result;

        do
        {
            result = waitpid(
                worker.pid,
                &status,
                0);
        } while (result == -1 && errno == EINTR);

        if (result == worker.pid)
        {
            std::cout << "Worker process "
                      << worker.pid << " stopped\n";
        }
        else
        {
            std::cerr << "Could not reap worker "
                      << worker.pid << ": "
                      << std::strerror(errno) << '\n';
        }

        worker.pid = -1;
    }

    workers.clear();
}

// ==================================================
// Shutdown
// ==================================================

void ProcessPool::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(pool_mutex);

        if (stopping)
            return;
    }

    // Finish all accepted jobs before stopping workers.
    wait_idle();

    {
        std::lock_guard<std::mutex> lock(pool_mutex);
        stopping = true;
    }

    job_available.notify_all();
    all_jobs_completed.notify_all();

    if (manager_thread.joinable())
        manager_thread.join();

    stop_workers();
}
