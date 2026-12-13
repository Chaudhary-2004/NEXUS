
#include "worker/job_runner.h"

#include <iostream>
#include <stdexcept>
#include <variant>
#include <vector>
#include <string>
#include <algorithm>
#include <limits>
#include <cerrno>

#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

using namespace std;

namespace
{
    constexpr size_t MAX_OUTPUT_SIZE = 1024;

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

        if (pipe(output_pipe) == -1)
            throw runtime_error("Failed to create output pipe");

        pid_t pid = fork();

        if (pid == -1)
        {
            close(output_pipe[0]);
            close(output_pipe[1]);
            throw runtime_error("fork() failed");
        }

        // Child process
        if (pid == 0)
        {
            close(output_pipe[0]);

            if (!working_directory.empty())
            {
                if (chdir(working_directory.c_str()) == -1)
                    _exit(126);
            }

            if (dup2(output_pipe[1], STDOUT_FILENO) == -1 ||
                dup2(output_pipe[1], STDERR_FILENO) == -1)
            {
                _exit(126);
            }

            close(output_pipe[1]);

            execvp(executable.c_str(), argv.data());

            _exit(127);
        }

        // Parent process
        close(output_pipe[1]);

        size_t output_size = 0;
        char buffer[256];

        while (true)
        {
            ssize_t n = read(
                output_pipe[0],
                buffer,
                sizeof(buffer));

            if (n > 0)
            {
                size_t available =
                    MAX_OUTPUT_SIZE - 1 - output_size;

                size_t copy_size =
                    min(available, static_cast<size_t>(n));

                if (copy_size > 0)
                {
                    r.output.append(buffer, copy_size);
                    output_size += copy_size;
                }
            }
            else if (n == 0)
            {
                break;
            }
            else if (errno == EINTR)
            {
                continue;
            }
            else
            {
                close(output_pipe[0]);

                int status = 0;

                while (waitpid(pid, &status, 0) == -1 &&
                       errno == EINTR)
                {
                }

                throw runtime_error("Failed to read command output");
            }
        }

        close(output_pipe[0]);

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

            if (!r.output.empty())
                r.error += "\nDetails:\n" + r.output;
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

        return run_command("/usr/bin/python3", args);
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

        return run_command("/usr/bin/python3", args);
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

        return run_command(p.compiler, args);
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
