
#ifndef JOB_RESULT_H
#define JOB_RESULT_H

#include <string>
#include <vector>
#include <optional>

struct JobExecutionResult
{
    int exit_code = 0;

    std::string output;
    std::string standard_error;
    std::string error;

    std::optional<long long> numeric_result;

    std::vector<std::string> output_files;
};

#endif
