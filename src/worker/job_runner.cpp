
#include "worker/job_runner.h"

#include <iostream>
#include <stdexcept>
#include <variant>
#include <vector>
#include <string>
#include <algorithm>
#include <limits>
#include <cerrno>
#include <poll.h>

#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

using namespace std;

namespace
{
    // Executes an external program and captures stdout/stderr.
    JobExecutionResult run_command(
        const string &executable,
        const vector<string> &arguments,
        const string &working_directory = "")
    {
        JobExecutionResult r;

        if (executable.empty())
            throw runtime_error("Executable path is empty");

        vector<string> args;
        args.push_back(executable);

        for (const auto &a : arguments)
            args.push_back(a);

        vector<char *> argv;

        for (auto &a : args)
            argv.push_back(a.data());

        argv.push_back(nullptr);

        int output_pipe[2];
        int error_pipe[2];

        if (pipe(output_pipe) == -1)
            throw runtime_error("Failed to create output pipe");

        if (pipe(error_pipe) == -1)
        {
            close(output_pipe[0]);
            close(output_pipe[1]);
            throw runtime_error("Failed to create error pipe");
        }

        pid_t pid = fork();

        if (pid == -1)
        {
            close(output_pipe[0]);
            close(output_pipe[1]);
            close(error_pipe[0]);
            close(error_pipe[1]);
            throw runtime_error("fork() failed");
        }

        // Child process
        if (pid == 0)
        {
            close(output_pipe[0]);
            close(error_pipe[0]);

            if (dup2(output_pipe[1], STDOUT_FILENO) == -1 ||
                dup2(error_pipe[1], STDERR_FILENO) == -1)
            {
                _exit(126);
            }

            close(output_pipe[1]);
            close(error_pipe[1]);

            if (!working_directory.empty() &&
                chdir(working_directory.c_str()) == -1)
            {
                const char message[] = "chdir() failed\n";
                write(STDERR_FILENO, message, sizeof(message) - 1);
                _exit(126);
            }

            execvp(executable.c_str(), argv.data());

            const char message[] = "execvp() failed\n";
            write(STDERR_FILENO, message, sizeof(message) - 1);
            _exit(127);
        }

        // Parent process
        close(output_pipe[1]);
        close(error_pipe[1]);

        pollfd descriptors[] = {
            {output_pipe[0], POLLIN, 0},
            {error_pipe[0], POLLIN, 0}};
        string *streams[] = {&r.output, &r.standard_error};
        char buffer[4096];

        while (descriptors[0].fd != -1 || descriptors[1].fd != -1)
        {
            int ready;
            do
            {
                ready = poll(descriptors, 2, -1);
            }
            while (ready == -1 && errno == EINTR);

            if (ready == -1)
            {
                close(descriptors[0].fd);
                close(descriptors[1].fd);
                int status = 0;
                while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
                {
                }
                throw runtime_error("Failed to poll command output");
            }

            for (size_t i = 0; i < 2; ++i)
            {
                if (descriptors[i].fd == -1 ||
                    !(descriptors[i].revents & (POLLIN | POLLHUP | POLLERR)))
                    continue;

                ssize_t n;
                do
                {
                    n = read(descriptors[i].fd, buffer, sizeof(buffer));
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
                    int status = 0;
                    while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
                    {
                    }
                    throw runtime_error("Failed to read command output");
                }
            }
        }

        int status = 0;
        pid_t waited;

        do
        {
            waited = waitpid(pid, &status, 0);
        }
        while (waited == -1 && errno == EINTR);

        if (waited == -1)
            throw runtime_error("waitpid() failed");

        if (WIFEXITED(status))
            r.exit_code = WEXITSTATUS(status);
        else if (WIFSIGNALED(status))
            r.exit_code = 128 + WTERMSIG(status);
        else
            r.exit_code = 1;

        if (r.exit_code != 0)
        {
            r.error =
                "Command failed with exit code " +
                to_string(r.exit_code);
        }

        return r;
    }

    long long calculate_sum(long long start, long long end)
    {
        long long sum = 0;

        for (long long i = start;; ++i)
        {
            if ((i > 0 && sum > numeric_limits<long long>::max() - i) ||
                (i < 0 && sum < numeric_limits<long long>::min() - i))
            {
                throw overflow_error("Sum overflow");
            }

            sum += i;

            if (i == end)
                break;
        }

        return sum;
    }

    void record_output_file_if_present(
        JobExecutionResult &result,
        const string &path)
    {
        if (result.exit_code == 0 &&
            !path.empty() &&
            access(path.c_str(), F_OK) == 0)
        {
            result.output_files.push_back(path);
        }
    }
}

// Shared execution engine
JobExecutionResult run_job(
    JobType type,
    const JobPayload &payload)
{
    JobExecutionResult r;

    switch (type)
    {
    case JobType::SUM_RANGE:
    {
        const SumPayload &p = get<SumPayload>(payload);

        r.numeric_result = calculate_sum(p.start, p.end);
        r.output = "SUM_RANGE completed successfully";

        return r;
    }

    case JobType::NATIVE_EXECUTABLE:
    {
        const NativeExecutablePayload &p =
            get<NativeExecutablePayload>(payload);

        return run_command(
            p.executable_path,
            p.arguments);
    }

    case JobType::PYTHON_SCRIPT:
    {
        const PythonPayload &p =
            get<PythonPayload>(payload);

        vector<string> args;
        args.push_back(p.script_path);

        args.insert(
            args.end(),
            p.arguments.begin(),
            p.arguments.end());

        return run_command("/usr/bin/python3", args);
    }

    case JobType::ML_TRAINING:
    {
        const MLTrainingPayload &p =
            get<MLTrainingPayload>(payload);

        vector<string> args = {
            p.script_path,
            p.dataset_path,
            p.model_output_path
        };

        args.insert(
            args.end(),
            p.parameters.begin(),
            p.parameters.end());

        r = run_command("/usr/bin/python3", args);
        record_output_file_if_present(r, p.model_output_path);
        return r;
    }

    case JobType::ML_INFERENCE:
    {
        const MLInferencePayload &p =
            get<MLInferencePayload>(payload);

        vector<string> args = {
            p.script_path,
            p.model_path,
            p.input_path
        };

        return run_command("/usr/bin/python3", args);
    }

    case JobType::DATA_PROCESSING:
    {
        const DataProcessingPayload &p =
            get<DataProcessingPayload>(payload);

        vector<string> args = {
            p.script_path,
            p.input_path,
            p.output_path
        };

        r = run_command("/usr/bin/python3", args);
        record_output_file_if_present(r, p.output_path);
        return r;
    }

    case JobType::CODE_COMPILATION:
    {
        const CompilationPayload &p =
            get<CompilationPayload>(payload);

        vector<string> args = {
            p.source_path,
            "-o",
            p.output_path
        };

        r = run_command(p.compiler, args);
        record_output_file_if_present(r, p.output_path);
        return r;
    }

    case JobType::AUTOMATED_TESTING:
    {
        const TestingPayload &p =
            get<TestingPayload>(payload);

        return run_command(
            "/bin/sh",
            {"-c", p.test_command},
            p.working_directory);
    }

    default:
        throw runtime_error("Unsupported job type");
    }
}
