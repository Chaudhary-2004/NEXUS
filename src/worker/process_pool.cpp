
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

#include <vector>
#include <algorithm>
#include <cstring>
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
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

        std::string output;
        std::string standard_error;
        std::string execution_error;

        try
        {
            // ==========================================
            // SUM_RANGE
            // ==========================================

            if (msg.job_type == static_cast<int>(JobType::SUM_RANGE))
            {
                if (msg.start > msg.end)
                    throw std::runtime_error("Invalid SUM_RANGE payload");

                long long sum = 0;

                for (long long i = msg.start;; ++i)
                {
                    if (i > 0 && sum > LLONG_MAX - i)
                        throw std::overflow_error("SUM_RANGE overflow");

                    if (i < 0 && sum < LLONG_MIN - i)
                        throw std::overflow_error("SUM_RANGE overflow");

                    sum += i;

                    if (i == msg.end)
                        break;
                }

                result.success = 1;
                result.exit_code = 0;
                result.has_numeric_result = 1;
                result.numeric_result = sum;

                output = "SUM_RANGE completed successfully";
            }

            // ==========================================
            // GENERIC EXECUTABLE JOBS
            // ==========================================

            else
            {
                // Check whether this job type uses
                // the generic executable representation.

                bool executable_job =
                    msg.job_type ==
                        static_cast<int>(JobType::NATIVE_EXECUTABLE) ||
                    msg.job_type ==
                        static_cast<int>(JobType::PYTHON_SCRIPT) ||
                    msg.job_type ==
                        static_cast<int>(JobType::ML_TRAINING) ||
                    msg.job_type ==
                        static_cast<int>(JobType::ML_INFERENCE) ||
                    msg.job_type ==
                        static_cast<int>(JobType::DATA_PROCESSING) ||
                    msg.job_type ==
                        static_cast<int>(JobType::CODE_COMPILATION) ||
                    msg.job_type ==
                        static_cast<int>(JobType::AUTOMATED_TESTING);

                if (!executable_job)
                    throw std::runtime_error("Unsupported job type");

                // --------------------------------------
                // Validate executable path
                // --------------------------------------

                if (!has_null_terminator(
                        msg.executable_path,
                        MAX_EXECUTABLE_PATH))
                    throw std::runtime_error("Invalid executable path");

                std::string path(msg.executable_path);

                if (path.empty())
                    throw std::runtime_error("Executable path is empty");

                // --------------------------------------
                // Validate argument count
                // --------------------------------------

                if (msg.argument_count < 0 ||
                    msg.argument_count >
                        static_cast<int>(MAX_EXECUTABLE_ARGS))
                    throw std::runtime_error("Invalid argument count");

                // --------------------------------------
                // Construct argv
                // --------------------------------------

                std::vector<std::string> args;

                // argv[0] is conventionally the executable name.
                args.push_back(path);

                for (int i = 0; i < msg.argument_count; i++)
                {
                    if (!has_null_terminator(
                            msg.arguments[i],
                            MAX_EXECUTABLE_ARG_SIZE))
                        throw std::runtime_error(
                            "Invalid executable argument");

                    args.emplace_back(msg.arguments[i]);
                }

                // execvp() requires an array of char pointers
                // ending with nullptr.

                std::vector<char *> argv;

                for (auto &a : args)
                    argv.push_back(a.data());

                argv.push_back(nullptr);

                // --------------------------------------
                // Create output pipe
                // --------------------------------------

                int output_pipe[2];
                int error_pipe[2];

                if (pipe(output_pipe) == -1)
                    throw std::runtime_error(
                        "Failed to create output pipe");

                if (pipe(error_pipe) == -1)
                {
                    close(output_pipe[0]);
                    close(output_pipe[1]);
                    throw std::runtime_error(
                        "Failed to create error pipe");
                }

                // --------------------------------------
                // Create child process
                // --------------------------------------

                pid_t pid = fork();

                if (pid == -1)
                {
                    close(output_pipe[0]);
                    close(output_pipe[1]);
                    close(error_pipe[0]);
                    close(error_pipe[1]);

                    throw std::runtime_error("fork() failed");
                }

                // ======================================
                // CHILD PROCESS
                // ======================================

                if (pid == 0)
                {
                    close(output_pipe[0]);
                    close(error_pipe[0]);

                    if (msg.job_type ==
                        static_cast<int>(JobType::AUTOMATED_TESTING))
                    {
                        if (!has_null_terminator(
                                msg.working_directory,
                                MAX_WORKING_DIRECTORY))
                        {
                            _exit(126);
                        }

                        if (msg.working_directory[0] == '\0' ||
                            chdir(msg.working_directory) == -1)
                        {
                            const char *error = "chdir() failed\n";

                            write(error_pipe[1], error, strlen(error));

                            close(output_pipe[1]);
                            close(error_pipe[1]);

                            _exit(126);
                        }
                    }
                    // Redirect stdout and stderr to independent pipes.
                    if (dup2(output_pipe[1], STDOUT_FILENO) == -1 ||
                        dup2(error_pipe[1], STDERR_FILENO) == -1)
                    {
                        const char *error = "dup2() failed\n";

                        write(
                            error_pipe[1],
                            error,
                            strlen(error));

                        close(output_pipe[1]);
                        close(error_pipe[1]);

                        _exit(126);
                    }

                    close(output_pipe[1]);
                    close(error_pipe[1]);

                    // The executed program does not need
                    // the worker's communication pipes.
                    close(read_fd);
                    close(write_fd);

                    // Replace this child process with
                    // the requested executable.
                    execvp(path.c_str(), argv.data());

                    // Reached only if execvp() fails.
                    const char *error = "execvp() failed\n";

                    write(STDERR_FILENO, error, strlen(error));

                    _exit(127);
                }

                // ======================================
                // PARENT WORKER PROCESS
                // ======================================

                close(output_pipe[1]);
                close(error_pipe[1]);

                pollfd descriptors[] = {
                    {output_pipe[0], POLLIN, 0},
                    {error_pipe[0], POLLIN, 0}};
                std::string *streams[] = {&output, &standard_error};
                char buffer[256];

                while (descriptors[0].fd != -1 ||
                       descriptors[1].fd != -1)
                {
                    int ready;
                    do
                    {
                        ready = poll(descriptors, 2, -1);
                    }
                    while (ready == -1 && errno == EINTR);

                    if (ready == -1)
                        throw std::runtime_error(
                            "Failed to poll executable output");

                    for (size_t i = 0; i < 2; ++i)
                    {
                        if (descriptors[i].fd == -1 ||
                            !(descriptors[i].revents &
                              (POLLIN | POLLHUP | POLLERR)))
                            continue;

                        ssize_t n;
                        do
                        {
                            n = read(
                                descriptors[i].fd,
                                buffer,
                                sizeof(buffer));
                        }
                        while (n == -1 && errno == EINTR);

                        if (n > 0)
                        {
                            streams[i]->append(buffer, static_cast<size_t>(n));
                        }
                        else if (n == 0)
                        {
                            close(descriptors[i].fd);
                            descriptors[i].fd = -1;
                        }
                        else
                        {
                            close(descriptors[0].fd);
                            close(descriptors[1].fd);
                            throw std::runtime_error(
                                "Failed to read executable output");
                        }
                    }
                }

                // --------------------------------------
                // Wait for child process
                // --------------------------------------

                int status = 0;
                pid_t waited;

                do
                {
                    waited = waitpid(pid, &status, 0);
                } while (waited == -1 && errno == EINTR);

                if (waited == -1)
                    throw std::runtime_error("waitpid() failed");

                // --------------------------------------
                // Determine execution status
                // --------------------------------------

                if (WIFEXITED(status))
                {
                    result.exit_code = WEXITSTATUS(status);
                }
                else if (WIFSIGNALED(status))
                {
                    result.exit_code = 128 + WTERMSIG(status);
                }
                else
                {
                    result.exit_code = 1;
                }

                result.has_numeric_result = 0;

                result.success =
                    (result.exit_code == 0) ? 1 : 0;

                if (result.success == 0)
                {
                    std::string error =
                        "Executable failed with exit code " +
                        std::to_string(result.exit_code);

                    execution_error = error;
                }
            }
        }
        catch (const std::exception &e)
        {
            result.success = 0;
            result.exit_code = 1;
            result.has_numeric_result = 0;
            execution_error = e.what();
        }

        result.output_size = output.size();
        result.standard_error_size = standard_error.size();
        result.error_size = execution_error.size();

        // Send the result header and captured streams to the coordinator.
        if (!write_full(write_fd, &result, sizeof(result)) ||
            !write_full(write_fd, output.data(), output.size()) ||
            !write_full(write_fd, standard_error.data(), standard_error.size()) ||
            !write_full(write_fd, execution_error.data(), execution_error.size()))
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

bool ProcessPool::cancel_job(const std::string &job_id)
{
    std::lock_guard<std::mutex> lock(pool_mutex);

    if (stopping)
        return false;

    // Attempt to cancel a job that is still in the queue.
    bool cancelled = queue.cancel_job(job_id);

    if (!cancelled)
        return false;

    // This job is no longer outstanding.
    if (outstanding_jobs > 0)
        --outstanding_jobs;

    all_jobs_completed.notify_all();

    return true;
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

        // Cancelled jobs remain physically in the priority queue.
        // Skip them instead of trying to execute them.

        if (!job)
            break;

        // Skip cancelled jobs
        if (job->get_status() == JobStatus::CANCELLED)
        {
            continue;
        }
        const auto &id = job->get_spec().id;

        auto reject_job = [&](const std::string &error)
        {
            job->mark_running("coordinator");
            job->mark_failed(error);

            {
                std::lock_guard<std::mutex> lock(pool_mutex);

                if (outstanding_jobs > 0)
                    --outstanding_jobs;
            }

            all_jobs_completed.notify_all();
        };

        // Validate job ID.
        if (id.empty() || id.size() >= MAX_JOB_ID ||
            id.find('\0') != std::string::npos)
        {
            reject_job("Invalid or excessively long job ID");
            continue;
        }

        ProcessJobMessage msg{};

        msg.command = PROCESS_EXECUTE;
        msg.job_type = static_cast<int>(job->get_spec().type);

        std::strncpy(
            msg.job_id,
            id.c_str(),
            MAX_JOB_ID - 1);

        // --------------------------------------------------
        // Helper: serialize a generic executable command
        // --------------------------------------------------

        auto prepare_executable =
            [&](const std::string &path,
                const std::vector<std::string> &args) -> bool
        {
            if (path.empty() ||
                path.size() >= MAX_EXECUTABLE_PATH ||
                path.find('\0') != std::string::npos)
                return false;

            if (args.size() > MAX_EXECUTABLE_ARGS)
                return false;

            for (const auto &a : args)
            {
                if (a.size() >= MAX_EXECUTABLE_ARG_SIZE ||
                    a.find('\0') != std::string::npos)
                    return false;
            }

            std::strncpy(
                msg.executable_path,
                path.c_str(),
                MAX_EXECUTABLE_PATH - 1);

            msg.argument_count = static_cast<int>(args.size());

            for (size_t i = 0; i < args.size(); i++)
            {
                std::strncpy(
                    msg.arguments[i],
                    args[i].c_str(),
                    MAX_EXECUTABLE_ARG_SIZE - 1);
            }

            return true;
        };

        bool prepared = true;

        const auto &payload = job->get_spec().payload;

        // --------------------------------------------------
        // SUM_RANGE
        // --------------------------------------------------

        if (job->get_spec().type == JobType::SUM_RANGE)
        {
            const auto &p = std::get<SumPayload>(payload);

            msg.start = p.start;
            msg.end = p.end;
        }

        // --------------------------------------------------
        // NATIVE_EXECUTABLE
        // --------------------------------------------------

        else if (job->get_spec().type == JobType::NATIVE_EXECUTABLE)
        {
            const auto &p =
                std::get<NativeExecutablePayload>(payload);

            prepared = prepare_executable(
                p.executable_path,
                p.arguments);
        }

        // --------------------------------------------------
        // PYTHON_SCRIPT
        // --------------------------------------------------

        else if (job->get_spec().type == JobType::PYTHON_SCRIPT)
        {
            const auto &p = std::get<PythonPayload>(payload);

            std::vector<std::string> args;

            args.push_back(p.script_path);

            args.insert(
                args.end(),
                p.arguments.begin(),
                p.arguments.end());

            prepared = prepare_executable(
                "/usr/bin/python3",
                args);
        }

        // --------------------------------------------------
        // ML_TRAINING
        // --------------------------------------------------

        else if (job->get_spec().type == JobType::ML_TRAINING)
        {
            const auto &p = std::get<MLTrainingPayload>(payload);

            std::vector<std::string> args;

            args.push_back(p.script_path);
            args.push_back(p.dataset_path);
            args.push_back(p.model_output_path);

            args.insert(
                args.end(),
                p.parameters.begin(),
                p.parameters.end());

            prepared = prepare_executable(
                "/usr/bin/python3",
                args);
        }

        // --------------------------------------------------
        // ML_INFERENCE
        // --------------------------------------------------

        else if (job->get_spec().type == JobType::ML_INFERENCE)
        {
            const auto &p = std::get<MLInferencePayload>(payload);

            std::vector<std::string> args;

            args.push_back(p.script_path);
            args.push_back(p.model_path);
            args.push_back(p.input_path);

            prepared = prepare_executable(
                "/usr/bin/python3",
                args);
        }

        // --------------------------------------------------
        // DATA_PROCESSING
        // --------------------------------------------------

        else if (job->get_spec().type == JobType::DATA_PROCESSING)
        {
            const auto &p = std::get<DataProcessingPayload>(payload);

            std::vector<std::string> args;

            args.push_back(p.script_path);
            args.push_back(p.input_path);
            args.push_back(p.output_path);

            prepared = prepare_executable(
                "/usr/bin/python3",
                args);
        }
        else if (job->get_spec().type == JobType::CODE_COMPILATION)
        {
            const auto &p = std::get<CompilationPayload>(payload);

            std::vector<std::string> args;

            args.push_back(p.source_path);
            args.push_back("-o");
            args.push_back(p.output_path);

            prepared = prepare_executable(
                p.compiler,
                args);
        }

        else if (job->get_spec().type == JobType::AUTOMATED_TESTING)
        {
            const auto &p = std::get<TestingPayload>(payload);

            if (p.test_command.empty() ||
                p.test_command.find('\0') != std::string::npos ||
                p.working_directory.empty() ||
                p.working_directory.size() >= MAX_WORKING_DIRECTORY ||
                p.working_directory.find('\0') != std::string::npos)
            {
                prepared = false;
            }
            else
            {
                std::vector<std::string> args;

                args.push_back("-c");
                args.push_back(p.test_command);

                prepared = prepare_executable("/bin/sh", args);

                if (prepared)
                {
                    std::strncpy(
                        msg.working_directory,
                        p.working_directory.c_str(),
                        MAX_WORKING_DIRECTORY - 1);
                }
            }
        }
        else
        {
            prepared = false;
        }

        // Reject unsupported or invalid payloads.
        if (!prepared)
        {
            reject_job(
                "Unsupported job type or invalid executable payload");
            continue;
        }

        // Assign job to worker.
        job->mark_running(
            "process-" + std::to_string(worker.pid));

        msg.attempt_count = job->get_attempt_count();

        if (!write_full(worker.write_fd, &msg, sizeof(msg)))
        {
            job->mark_failed(
                "Failed to send job to worker process");

            if (job->get_status() == JobStatus::RETRYING)
            {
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

    int ready = poll(fds.data(), fds.size(), 100);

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
        if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR)))
            continue;

        auto &worker = workers[worker_indices[i]];

        ProcessResultMessage result{};

        bool received = read_full(
            worker.read_fd,
            &result,
            sizeof(result));

        std::string output;
        std::string standard_error;
        std::string execution_error;
        if (received)
        {
            output.resize(result.output_size);
            standard_error.resize(result.standard_error_size);
            execution_error.resize(result.error_size);

            received =
                read_full(worker.read_fd, output.data(), output.size()) &&
                read_full(
                    worker.read_fd,
                    standard_error.data(),
                    standard_error.size()) &&
                read_full(
                    worker.read_fd,
                    execution_error.data(),
                    execution_error.size());
        }

        auto job = worker.current_job;

        bool valid_result =
            received &&
            job &&
            has_null_terminator(result.job_id, MAX_JOB_ID) &&
            bounded_string(result.job_id, MAX_JOB_ID) ==
                job->get_spec().id &&
            (result.success == 0 || result.success == 1) &&
            (result.has_numeric_result == 0 ||
             result.has_numeric_result == 1);

        if (job)
        {
            if (valid_result && result.success == 1)
            {
                JobExecutionResult r;

                r.exit_code = result.exit_code;
                r.output = std::move(output);
                r.standard_error = std::move(standard_error);

                if (result.has_numeric_result == 1)
                {
                    r.numeric_result = result.numeric_result;
                }

                std::string output_path;
                if (job->get_spec().type == JobType::CODE_COMPILATION)
                {
                    output_path =
                        get<CompilationPayload>(job->get_spec().payload).output_path;
                }
                else if (job->get_spec().type == JobType::ML_TRAINING)
                {
                    output_path =
                        get<MLTrainingPayload>(job->get_spec().payload).model_output_path;
                }
                else if (job->get_spec().type == JobType::DATA_PROCESSING)
                {
                    output_path =
                        get<DataProcessingPayload>(job->get_spec().payload).output_path;
                }

                if (!output_path.empty() && access(output_path.c_str(), F_OK) == 0)
                {
                    r.output_files.push_back(output_path);
                }

                job->mark_succeeded(r);

                {
                    std::lock_guard<std::mutex> lock(pool_mutex);

                    if (outstanding_jobs > 0)
                        --outstanding_jobs;
                }

                std::cout << "Process " << worker.pid
                          << " completed job "
                          << result.job_id
                          << " | Result: ";

                if (r.numeric_result.has_value())
                    std::cout << r.numeric_result.value();
                else
                    std::cout << "No numeric result";

                std::cout << '\n';
            }

            else
            {
                JobExecutionResult r;

                if (!received)
                {
                    r.exit_code = 1;
                    r.error = "Worker process disconnected";
                }
                else if (!valid_result)
                {
                    r.exit_code = 1;
                    r.error = "Invalid result received from worker";
                }
                else
                {
                    r.exit_code = result.exit_code;

                    r.output = std::move(output);
                    r.standard_error = std::move(standard_error);

                    r.error = std::move(execution_error);

                    if (result.has_numeric_result == 1)
                    {
                        r.numeric_result = result.numeric_result;
                    }

                    if (r.error.empty())
                    {
                        r.error = "Worker reported an unspecified error";
                    }
                }

                job->mark_failed(r);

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

                std::cerr << "Process " << worker.pid
                          << " failed job "
                          << job->get_spec().id
                          << " | " << r.error << '\n';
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
