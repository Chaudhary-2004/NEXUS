
#include "database/database.h"

#include <iostream>
#include <cstdlib>
#include <stdexcept>
#include <mutex>

#include <mysql_driver.h>
#include <cppconn/statement.h>
#include <cppconn/prepared_statement.h>
#include <cppconn/resultset.h>
#include <cppconn/exception.h>

using namespace std;

// =========================================
// HELPER: READ NULLABLE STRING
// =========================================

static string get_nullable_string(
    sql::ResultSet *res,
    unsigned int column)
{
    if (res->isNull(column))
    {
        return "";
    }

    return res->getString(column);
}

// =========================================
// DATABASE CONSTRUCTOR
// =========================================

Database::Database()
{
}

// =========================================
// ESTABLISH DATABASE CONNECTION
// =========================================

void Database::connect()
{
    lock_guard<mutex> lock(database_mutex);

    const char *password = getenv("NEXUS_DB_PASSWORD");

    if (password == nullptr)
    {
        throw runtime_error("Database password not configured");
    }

    try
    {
        sql::mysql::MySQL_Driver *driver =
            sql::mysql::get_mysql_driver_instance();

        connection.reset(
            driver->connect(
                "tcp://127.0.0.1:3306",
                "nexus_app",
                password));

        connection->setSchema("nexus_db");

        cout << "Connected to NEXUS database successfully!"
             << endl;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("MySQL connection failed: ") + e.what());
    }
}

// =========================================
// CHECK DATABASE CONNECTION
// =========================================

bool Database::is_connected() const
{
    lock_guard<mutex> lock(database_mutex);

    return connection != nullptr && connection->isValid();
}

// =========================================
// INSERT NEW JOB
// =========================================

void Database::insert_job(
    const string &job_id,
    const string &job_type,
    const string &status,
    int priority,
    const string &payload,
    int max_attempts)
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::PreparedStatement> stmt(
            connection->prepareStatement(
                "INSERT INTO jobs "
                "(job_id, job_type, status, priority, payload, "
                "max_attempts) "
                "VALUES (?, ?, ?, ?, ?, ?)"));

        stmt->setString(1, job_id);
        stmt->setString(2, job_type);
        stmt->setString(3, status);
        stmt->setInt(4, priority);
        stmt->setString(5, payload);
        stmt->setInt(6, max_attempts);

        int affected = stmt->executeUpdate();

        if (affected == 0)
        {
            throw runtime_error("Job not found in database: " + job_id);
        }

        cout << "Job saved in MySQL: " << job_id << endl;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to insert job into MySQL: ") + e.what());
    }
}

// =========================================
// UPDATE JOB WHEN WORKER STARTS EXECUTION
// =========================================

void Database::update_job_running(
    const string &job_id,
    const string &worker_id,
    int attempt_count)
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::PreparedStatement> stmt(
            connection->prepareStatement(
                "UPDATE jobs SET "
                "status = ?, "
                "worker_id = ?, "
                "attempt_count = ?, "
                "started_at = COALESCE(started_at, CURRENT_TIMESTAMP), "
                "completed_at = NULL "
                "WHERE job_id = ?"));

        stmt->setString(1, "RUNNING");
        stmt->setString(2, worker_id);
        stmt->setInt(3, attempt_count);
        stmt->setString(4, job_id);

        stmt->executeUpdate();

        cout << "Job started in MySQL: " << job_id << endl;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to update running job: ") + e.what());
    }
}

// =========================================
// UPDATE JOB AFTER EXECUTION
// =========================================

void Database::update_job_finished(
    const string &job_id,
    const string &status,
    const string &output,
    const string &error)
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::PreparedStatement> stmt(
            connection->prepareStatement(
                "UPDATE jobs SET "
                "status = ?, "
                "output = ?, "
                "error = ?, "
                "completed_at = CASE "
                "WHEN ? IN ('SUCCEEDED', 'FAILED', 'CANCELLED') "
                "THEN CURRENT_TIMESTAMP "
                "ELSE NULL END "
                "WHERE job_id = ?"));

        stmt->setString(1, status);
        stmt->setString(2, output);
        stmt->setString(3, error);
        stmt->setString(4, status);
        stmt->setString(5, job_id);

        stmt->executeUpdate();

        cout << "Job updated in MySQL: "
             << job_id << " [" << status << "]" << endl;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to update finished job: ") + e.what());
    }
}

// =========================================
// RETRIEVE ALL JOBS FROM MYSQL
// =========================================

vector<PersistedJob> Database::get_all_jobs()
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        vector<PersistedJob> jobs;

        unique_ptr<sql::Statement> stmt(
            connection->createStatement());

        unique_ptr<sql::ResultSet> res(
            stmt->executeQuery(
                "SELECT "
                "job_id, job_type, status, priority, payload, "
                "output, error, attempt_count, max_attempts, "
                "created_at, started_at, completed_at, worker_id "
                "FROM jobs "
                "ORDER BY created_at DESC, job_id DESC"));

        while (res->next())
        {
            PersistedJob job;

            job.job_id = res->getString(1);
            job.job_type = res->getString(2);
            job.status = res->getString(3);
            job.priority = res->getInt(4);

            job.payload = get_nullable_string(res.get(), 5);
            job.output = get_nullable_string(res.get(), 6);
            job.error = get_nullable_string(res.get(), 7);

            job.attempt_count = res->getInt(8);
            job.max_attempts = res->getInt(9);

            job.created_at = get_nullable_string(res.get(), 10);
            job.started_at = get_nullable_string(res.get(), 11);
            job.completed_at = get_nullable_string(res.get(), 12);

            job.worker_id = get_nullable_string(res.get(), 13);

            jobs.push_back(job);
        }

        return jobs;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to retrieve jobs from MySQL: ") + e.what());
    }
}

// =========================================
// RETRIEVE ONE JOB USING ITS ID
// =========================================

optional<PersistedJob> Database::get_job(
    const string &job_id)
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::PreparedStatement> stmt(
            connection->prepareStatement(
                "SELECT "
                "job_id, job_type, status, priority, payload, "
                "output, error, attempt_count, max_attempts, "
                "created_at, started_at, completed_at, worker_id "
                "FROM jobs "
                "WHERE job_id = ?"));

        stmt->setString(1, job_id);

        unique_ptr<sql::ResultSet> res(
            stmt->executeQuery());

        if (!res->next())
        {
            return nullopt;
        }

        PersistedJob job;

        job.job_id = res->getString(1);
        job.job_type = res->getString(2);
        job.status = res->getString(3);
        job.priority = res->getInt(4);

        job.payload = get_nullable_string(res.get(), 5);
        job.output = get_nullable_string(res.get(), 6);
        job.error = get_nullable_string(res.get(), 7);

        job.attempt_count = res->getInt(8);
        job.max_attempts = res->getInt(9);

        job.created_at = get_nullable_string(res.get(), 10);
        job.started_at = get_nullable_string(res.get(), 11);
        job.completed_at = get_nullable_string(res.get(), 12);

        job.worker_id = get_nullable_string(res.get(), 13);

        return job;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to retrieve job from MySQL: ") + e.what());
    }
}

// =========================================
// DELETE JOB
// =========================================

void Database::delete_job(const string &job_id)
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::PreparedStatement> stmt(
            connection->prepareStatement(
                "DELETE FROM jobs WHERE job_id = ?"));

        stmt->setString(1, job_id);
        stmt->executeUpdate();
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Failed to delete job from MySQL: ") + e.what());
    }
}

// =========================================
// TEST DATABASE CONNECTION
// =========================================

void Database::test_connection()
{
    lock_guard<mutex> lock(database_mutex);

    if (connection == nullptr || !connection->isValid())
    {
        throw runtime_error("Database is not connected");
    }

    try
    {
        unique_ptr<sql::Statement> stmt(
            connection->createStatement());

        unique_ptr<sql::ResultSet> res(
            stmt->executeQuery("SELECT DATABASE()"));

        if (res->next())
        {
            cout << "Currently connected database: "
                 << res->getString(1) << endl;
        }

        cout << "Database query executed successfully!"
             << endl;
    }
    catch (sql::SQLException &e)
    {
        throw runtime_error(
            string("Query execution failed: ") + e.what());
    }
}

// =========================================
// DESTRUCTOR
// =========================================

Database::~Database()
{
    lock_guard<mutex> lock(database_mutex);

    if (connection)
    {
        try
        {
            connection->close();
            cout << "Database connection closed." << endl;
        }
        catch (...)
        {
            // Do not allow exceptions to escape the destructor.
        }
    }
}
