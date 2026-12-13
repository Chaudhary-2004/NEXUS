
#ifndef JOB_H
#define JOB_H
#include "core/job_result.h"
#include <string>
#include <variant>
#include <optional>
#include <chrono>
#include <vector>
using namespace std;

// =========================================
// JOB TYPES
// =========================================

enum class JobType
{
    SUM_RANGE,
    PYTHON_SCRIPT,
    ML_TRAINING,
    ML_INFERENCE,
    DATA_PROCESSING,
    NATIVE_EXECUTABLE,
    CODE_COMPILATION,
    AUTOMATED_TESTING
};

// =========================================
// JOB PRIORITY
// =========================================

enum class JobPriority
{
    LOW,
    NORMAL,
    HIGH
};

// =========================================
// JOB STATUS
// =========================================

enum class JobStatus
{
    SUBMITTED,
    QUEUED,
    RUNNING,
    RETRYING,
    SUCCEEDED,
    FAILED,
    CANCELLED
};

// =========================================
// JOB PAYLOADS
// =========================================

// Existing numerical computation.
struct SumPayload
{
    long long start;
    long long end;
};

// Python script execution.
struct PythonPayload
{
    string script_path;
    vector<string> arguments;
};

// Machine learning training.
struct MLTrainingPayload
{
    string script_path;
    string dataset_path;
    string model_output_path;
    vector<string> parameters;
};

// Machine learning inference.
struct MLInferencePayload
{
    string script_path;
    string model_path;
    string input_path;
};

// General data processing.
struct DataProcessingPayload
{
    string script_path;
    string input_path;
    string output_path;
};

// Native executable.
struct NativeExecutablePayload
{
    string executable_path;
    vector<string> arguments;
};

// Code compilation.
struct CompilationPayload
{
    string source_path;
    string output_path;
    string compiler;
};

// Automated testing.
struct TestingPayload
{
    string test_command;
    string working_directory;
};

// =========================================
// GENERIC JOB PAYLOAD
// =========================================

using JobPayload = variant<
    SumPayload,
    PythonPayload,
    MLTrainingPayload,
    MLInferencePayload,
    DataProcessingPayload,
    NativeExecutablePayload,
    CompilationPayload,
    TestingPayload>;

// =========================================
// JOB SPECIFICATION
// =========================================

struct JobSpec
{
    string id;
    JobType type;
    JobPriority priority;
    JobPayload payload;
    int max_attempts = 3;
};

// =========================================
// JOB CLASS
// =========================================

class Job
{
private:
    JobSpec spec;
    JobStatus status;
    int attempt_count;
    string worker_id;
    optional<JobExecutionResult> result;
    string error;

    chrono::system_clock::time_point created_at;
    optional<chrono::system_clock::time_point> started_at;
    optional<chrono::system_clock::time_point> finished_at;

public:
    explicit Job(const JobSpec &spec);

    // Getters
    const JobSpec &get_spec() const;
    JobStatus get_status() const;
    int get_attempt_count() const;

    const optional<JobExecutionResult> &get_result() const;
    const string &get_error() const;
    const string &get_worker_id() const;

    // State management
    void mark_queued();
    void mark_running(const string &worker);
    void mark_succeeded(long long value);
    void mark_succeeded(const JobExecutionResult& result);
    void mark_failed(const string &message);
    void mark_failed(const JobExecutionResult &result);
    void mark_cancelled();
};

#endif
