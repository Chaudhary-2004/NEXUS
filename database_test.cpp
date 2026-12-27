
#include <iostream>
#include <memory>
#include <cstdlib>

#include <cppconn/driver.h>
#include <cppconn/connection.h>
#include <cppconn/statement.h>
#include <cppconn/resultset.h>
#include <cppconn/exception.h>

#include <mysql_driver.h>
#include <mysql_connection.h>

using namespace std;

int main()
{
    try
    {
        // Get the password from an environment variable
        const char* password = getenv("NEXUS_DB_PASSWORD");

        if (password == nullptr)
        {
            cout << "Database password not configured!" << endl;
            return 1;
        }

        // Get MySQL driver
        sql::mysql::MySQL_Driver* driver;
        driver = sql::mysql::get_mysql_driver_instance();

        // Connect to MySQL
        unique_ptr<sql::Connection> con(
            driver->connect(
                "tcp://127.0.0.1:3306",
                "nexus_app",
                password
            )
        );

        // Select our database
        con->setSchema("nexus_db");

        cout << "Connected to MySQL successfully!" << endl;

        // Create SQL statement
        unique_ptr<sql::Statement> stmt(
            con->createStatement()
        );

        // Execute SELECT query
        unique_ptr<sql::ResultSet> res(
            stmt->executeQuery("SELECT * FROM jobs")
        );

        // Display records
        while (res->next())
        {
            cout << "Job ID: "
                 << res->getString("job_id") << endl;

            cout << "Job Type: "
                 << res->getString("job_type") << endl;

            cout << "Status: "
                 << res->getString("status") << endl;

            cout << "----------------------" << endl;
        }

        cout << "Query executed successfully!" << endl;
    }
    catch (sql::SQLException &e)
    {
        cerr << "MySQL error: " << e.what() << endl;
        return 1;
    }

    return 0;
}
