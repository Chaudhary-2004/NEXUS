
#ifndef DATABASE_H
#define DATABASE_H

#include <memory>
#include <string>
#include <mutex>
#include <vector>
#include <optional>

#include <cppconn/connection.h>

#include "core/job_result.h"

// ==========================================
// PERSISTED JOB RECORD
// Represents a job retrieved from MySQL
// ==========================================

struct PersistedJob
{
    std::string job_id;
    std::string job_type;
    std::string status;

    int priority = 0;

    std::string payload;
    std::string output;
    std::string error;

    // Execution result information
    std::optional<int> exit_code;
    std::optional<long long> numeric_result;

    std::string standard_error;
    std::vector<std::string> output_files;

    // Execution tracking
    int attempt_count = 0;
    int max_attempts = 3;

    std::string worker_id;

    // Timestamps
    std::string created_at;
    std::string started_at;
    std::string completed_at;
};

// ==========================================
// DATABASE CLASS
// ==========================================

class Database
{
private:
    std::unique_ptr<sql::Connection> connection;

    // Protects the shared MySQL connection
    mutable std::mutex database_mutex;

public:
    Database();

    // Establish connection with MySQL
    void connect();

    // Check whether the connection is active
    bool is_connected() const;

    // Insert a newly submitted job
    void insert_job(
        const std::string &job_id,
        const std::string &job_type,
        const std::string &status,
        int priority,
        const std::string &payload,
        int max_attempts
    );

    // Update job when a worker picks it up
    void update_job_running(
        const std::string &job_id,
        const std::string &worker_id,
        int attempt_count
    );

    // Update job after execution finishes or enters retrying state
    void update_job_finished(
        const std::string &job_id,
        const std::string &status,
        const JobExecutionResult *result
    );

    // Retrieve all jobs from MySQL
    std::vector<PersistedJob> get_all_jobs();

    // Retrieve one job using its ID
    std::optional<PersistedJob> get_job(
        const std::string &job_id
    );

    // Delete a job record (retained for explicit deletion use)
    void delete_job(const std::string &job_id);

    // Test database connection
    void test_connection();

    // Close connection
    ~Database();
};

#endif
