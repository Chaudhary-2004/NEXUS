#ifndef JOB_H
#define JOB_H

#include <string>
#include <variant>
#include <optional>
#include <chrono>
using namespace std;
enum class JobType
{
    SUM_RANGE
};

enum class JobPriority
{
    LOW,
    NORMAL,
    HIGH
};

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

struct SumPayload
{
    long long start;
    long long end;
};

using JobPayload = variant<SumPayload>;

struct JobSpec
{
    string id;
    JobType type;
    JobPriority priority;
    JobPayload payload;
    int max_attempts = 3;
};

class Job
{
private:
    JobSpec spec;
    JobStatus status;
    int attempt_count;
    string worker_id;
    optional<long long> result;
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

    const optional<long long> &get_result() const;
    const string &get_error() const;
    const string &get_worker_id() const;
    // State management
    void mark_queued();
    void mark_running(const string &worker);
    void mark_succeeded(long long value);
    void mark_failed(const string &message);
    void mark_cancelled();
};

#endif