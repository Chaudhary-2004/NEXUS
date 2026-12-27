# NEXUS Distributed Compute Engine

NEXUS (Networked Execution and Unified Scheduling) is a C++20 distributed job execution system designed to execute computational tasks locally using worker threads or worker processes, and remotely through TCP-connected workers.

The system provides a unified job execution interface, priority-based scheduling, process monitoring, generic job execution results, network-based communication between distributed workers, an HTTP API, and MySQL-backed persistent job history.

## Features

- **Job Management:** Jobs contain an ID, type, priority, payload, status, attempt count, and execution result/error information.
- **Priority Queue:** Jobs are queued according to their priority.
- **Thread-Based Execution:** `WorkerPool` executes jobs concurrently using multiple worker threads.
- **Process-Based Execution:** `ProcessPool` executes jobs in separate processes and monitors workers for failures.
- **Crash Recovery:** The process pool detects worker-process failures and supports recovery and retry of assigned work.
- **Executor Abstraction:** `JobExecutor` provides a common interface for different execution backends.
- **Job Scheduling:** `JobScheduler` manages job submission, tracking, cancellation, and execution through the executor interface.
- **Generic Job Execution:** A shared `JobRunner` executes different job types using a common execution interface.
- **TCP Communication:** TCP clients and servers provide communication between the distributed server and remote workers.
- **Network Protocol:** Messages use a common protocol with typed message payloads.
- **Serialization:** Worker registrations, job assignments, and generic job results can be serialized and deserialized for network transmission.
- **Remote Workers:** Remote workers register with the server, receive job assignments, execute jobs, and return results.
- **Generic Execution Results:** Results contain an exit code, separately captured standard output and standard error, execution errors, optional numeric results, and generated output-file paths.
- **MySQL Persistence:** Job metadata, lifecycle status, attempts, payload, output, errors, and timestamps are stored in MySQL.
- **Job History API:** Historical jobs can be retrieved from MySQL, including after the API server restarts.
- **HTTP API:** The C++ backend exposes HTTP endpoints for submitting, retrieving, and cancelling jobs.
- **Graceful Shutdown:** Worker and server shutdown paths close sockets and join their threads.

## Supported Job Types

NEXUS currently supports eight job types:

| Job Type | Description |
|---|---|
| `SUM_RANGE` | Calculates the sum of an inclusive numerical range. |
| `PYTHON_SCRIPT` | Executes a Python script with command-line arguments. |
| `ML_TRAINING` | Executes a machine-learning training script. |
| `ML_INFERENCE` | Executes a machine-learning inference script. |
| `DATA_PROCESSING` | Executes a data-processing task. |
| `NATIVE_EXECUTABLE` | Executes a compiled native program. |
| `CODE_COMPILATION` | Compiles source code using a specified compiler. |
| `AUTOMATED_TESTING` | Executes an automated test command. |

The same generic execution mechanism is used by the local worker and process execution backends and the remote worker execution path.

## Project Structure

```text
NEXUS_Distributed_Compute_Engine/
│
├── include/
│   ├── core/          # Job definitions and execution results
│   ├── queue/         # Job queue declarations
│   ├── scheduler/     # Job scheduler declarations
│   ├── worker/        # Worker pools, executor and job runner
│   ├── network/       # TCP, protocol, server and remote worker declarations
│   ├── database/      # MySQL database interface
│   └── api/           # HTTP parser and router declarations
│
├── src/
│   ├── core/          # Job implementation
│   ├── queue/         # Job queue implementation
│   ├── scheduler/     # Job scheduler implementation
│   ├── worker/        # Worker pools and job execution implementation
│   ├── network/       # Networking and distributed execution implementation
│   ├── database/      # MySQL persistence implementation
│   ├── api/           # HTTP parser and router implementation
│   ├── main.cpp       # Main engine entry point
│   └── api_main.cpp   # HTTP API server entry point
│
├── frontend/          # React frontend and dashboard
├── tests/             # Test scripts, sample programs and test data
├── Makefile
└── README.md
```

## Architecture Overview

```text
                         NEXUS
                           |
                      JobScheduler
                           |
                       JobExecutor
                           |
              +------------+-------------+
              |            |             |
          WorkerPool   ProcessPool  DistributedServer
           (threads)   (processes)        |
                                      TCP Server
                                          |
                                   Remote Worker(s)


                 HTTP API Layer
                       |
                  JobScheduler
                       |
                  MySQL Database
                 (Job Persistence)
```

- `JobScheduler` manages job submission, tracking, and access to job history.
- `JobExecutor` provides a common execution interface.
- `WorkerPool` executes jobs using multiple threads.
- `ProcessPool` executes jobs using separate processes.
- `DistributedServer` dispatches jobs to remote workers through TCP.
- `RemoteWorker` receives assignments, executes jobs, and sends results back.
- `JobRunner` provides shared execution logic for the supported job types.
- `Database` manages MySQL connectivity and persistent job records.
- The HTTP API connects the React frontend to the NEXUS backend.

### Job Persistence Architecture

NEXUS uses two complementary mechanisms for managing job information:

**1. In-memory job management**

The `JobScheduler` maintains active job objects in an in-memory map. These objects are used for live execution, status tracking, and cancellation.

**2. Persistent job history**

The `Database` class stores job records in MySQL. Historical job information can be retrieved through the scheduler without depending on the in-memory job map.

This separation allows NEXUS to retain job history even after the backend process restarts. Previously stored jobs are retrieved as historical records; they are not automatically re-enqueued for execution.

## Distributed Execution Flow

Remote execution follows this sequence:

1. The distributed server starts and listens on its configured TCP port.
2. A remote worker connects to the server.
3. The worker sends a registration message containing its worker ID.
4. The server validates the registration and responds with an acknowledgement.
5. The server assigns a job to a registered worker.
6. The worker receives and deserializes the job assignment.
7. The worker executes the job using the shared `JobRunner`.
8. The worker serializes and sends the execution result to the server.
9. The server matches the result to the active job and updates the original job's status and result.

The network protocol defines message types for worker registration, registration acknowledgement, job assignment, job result, heartbeat, shutdown, and errors.

## Database Configuration

NEXUS uses **MySQL 8.4** with MySQL Connector/C++ for persistent job storage.

### Database Details

| Setting | Value |
|---|---|
| Database | `nexus_db` |
| Table | `jobs` |
| MySQL user | `nexus_app` |
| Host | `127.0.0.1` |
| Port | `3306` |
| Database connector | MySQL Connector/C++ |

### 1. Install MySQL and Connector/C++

Install MySQL Server and the MySQL Connector/C++ development library on your Linux system.

The project links against the Connector/C++ library using:

```makefile
MYSQL_LIBS = -lmysqlcppconn
```

### 2. Create the Database

Log in to MySQL:

```bash
sudo mysql
```

Create the database and application user:

```sql
CREATE DATABASE nexus_db;

CREATE USER 'nexus_app'@'localhost'
IDENTIFIED BY 'your_mysql_password';

GRANT ALL PRIVILEGES ON nexus_db.*
TO 'nexus_app'@'localhost';

FLUSH PRIVILEGES;
```

### 3. Create the Jobs Table

Select the database:

```sql
USE nexus_db;
```

Create the table:

```sql
CREATE TABLE jobs (
    job_id VARCHAR(100) NOT NULL PRIMARY KEY,
    job_type VARCHAR(50) NOT NULL,
    status VARCHAR(30) NOT NULL,
    priority INT DEFAULT 0,
    payload JSON,
    output TEXT,
    error TEXT,
    attempt_count INT DEFAULT 0,
    max_attempts INT DEFAULT 3,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    started_at TIMESTAMP DEFAULT NULL,
    completed_at TIMESTAMP DEFAULT NULL,
    worker_id VARCHAR(100) DEFAULT NULL
);
```

### 4. Configure the Database Password

The backend reads the MySQL password from the `NEXUS_DB_PASSWORD` environment variable.

Set it before starting NEXUS:

```bash
export NEXUS_DB_PASSWORD='your_mysql_password'
```

The password is not hardcoded into the source code or Makefile.

Keep the password private and do not commit it to Git.

## HTTP API

The C++ backend exposes an HTTP API on port `8080`.

The API acts as the communication layer between the React frontend and the NEXUS backend.

### Available Endpoints

| Method | Endpoint | Description |
|---|---|---|
| `GET` | `/` | Checks whether the API server is running. |
| `POST` | `/jobs` | Submits a new job. |
| `GET` | `/jobs` | Retrieves persisted job history from MySQL. |
| `GET` | `/jobs/{id}` | Retrieves a specific job record by ID. |
| `DELETE` | `/jobs/{id}` | Requests cancellation of an active queued job. |

### Job Submission

A job is submitted through:

```http
POST /jobs
```

The API validates the request, generates a unique job ID, creates a `JobSpec`, and submits it through `JobScheduler`.

The scheduler coordinates job execution and persistence.

### Retrieving Job History

```http
GET /jobs
```

Retrieves job records stored in MySQL, including jobs submitted during previous backend sessions.

### Retrieving a Specific Job

```http
GET /jobs/{id}
```

Retrieves the persisted record for the requested job ID.

If the ID does not exist in the database, the API returns a `404 Not Found` response.

### Cancelling a Job

```http
DELETE /jobs/{id}
```

Requests cancellation of a job managed by the running scheduler.

Cancellation currently applies to jobs that are still queued. Jobs already running or completed cannot be cancelled through this mechanism. A historical record that is no longer present in the in-memory scheduler cannot be cancelled.

## Build Requirements

- Linux
- C++ compiler with C++20 support (for example, `g++`)
- GNU Make
- POSIX threads and sockets
- MySQL Server 8.4
- MySQL Connector/C++ development library
- Python 3 for Python-based job execution and related tests
- Node.js and npm for the React frontend

## Build

From the project root:

```bash
make
```

The Makefile builds two executables:

```text
build/nexus
build/nexus_api
```

To build using multiple CPU cores:

```bash
make -j$(nproc)
```

To build only the API executable:

```bash
make build/nexus_api
```

To remove generated build files:

```bash
make clean
```

## Running NEXUS

NEXUS consists of two independently running components:

1. **C++ Backend:** Handles job submission, scheduling, execution, persistence, and API communication.
2. **React Frontend:** Provides the web dashboard for submitting jobs and monitoring execution.

Both components must be running to use the complete web application.

### 1. Start the MySQL Service

Ensure that MySQL is running:

```bash
sudo systemctl start mysql
```

### 2. Configure the Database Password

```bash
export NEXUS_DB_PASSWORD='your_mysql_password'
```

### 3. Start the C++ Backend

Open a terminal in the project root directory:

```bash
cd NEXUS_Distributed_Compute_Engine
```

Build the backend:

```bash
make -j$(nproc)
```

Start the API server:

```bash
make run-api
```

Alternatively:

```bash
./build/nexus_api
```

The backend API runs at:

```text
http://localhost:8080
```

To verify that the server is running, open another terminal and execute:

```bash
curl http://localhost:8080/
```

The server should return a response similar to:

```json
{
    "server": "NEXUS",
    "status": "running"
}
```

Keep this terminal running while using NEXUS.

### 4. Start the React Frontend

Open a second terminal and navigate to the frontend directory:

```bash
cd NEXUS_Distributed_Compute_Engine/frontend
```

Install the frontend dependencies (required for the initial setup):

```bash
npm install
```

Start the Vite development server:

```bash
npm run dev
```

The frontend will be available at:

```text
http://localhost:5173/NEXUS/
```

Open this URL in your browser to access the NEXUS dashboard.

### 5. Execution Workflow

Once both components are running:

1. Open the NEXUS dashboard in your browser.
2. Navigate to the Jobs section.
3. Click **Create Job**.
4. Select the supported job type and provide the required input.
5. Submit the job to the NEXUS backend.
6. The `JobScheduler` assigns the job to an available execution backend.
7. The job information and lifecycle updates are persisted in MySQL.
8. Monitor its status through the dashboard.
9. Open a completed job to inspect the available execution information.

### 6. Service Configuration

| Component | Address | Purpose |
|---|---|---|
| C++ Backend | `localhost:8080` | HTTP API and job execution |
| React Frontend | `localhost:5173/NEXUS/` | Web dashboard |
| MySQL | `127.0.0.1:3306` | Persistent job storage |
| API Health Check | `localhost:8080/` | Verify backend availability |

The frontend communicates with the backend through the configured Vite development proxy.

### 7. Stopping NEXUS

To stop the services:

- Switch to the backend terminal and press `Ctrl + C`.
- Switch to the frontend terminal and press `Ctrl + C`.

### 8. Rebuilding the Backend

Whenever backend source files are modified, rebuild the project:

```bash
make -j$(nproc)
```

Then restart the backend:

```bash
make run-api
```

Frontend changes are handled automatically by the Vite development server.



## FINAL SIMPLE RUNNING:(FOLLOW THIS)

1) Open Terminal:cd ~/Desktop/NEXUS_Distributed_Compute_Engine
2) Start mySql  sudo systemctl start mysql
3) check status sudo systemctl status mysql 
( you wil see  Active: active (running) )
4) build project  make -j$(nproc)
5) set your mysql password 
export NEXUS_DB_PASSWORD='your_mysql_password'

6) start nexus app 
make run-api

7) Retrieve all jobs:
curl http://127.0.0.1:8080/jobs


Submit a job:
curl -X POST http://127.0.0.1:8080/jobs \
-H "Content-Type: application/json" \
-d '{"type":"SUM_RANGE","start":1,"end":100}'


Retrieve a particular job:
curl http://127.0.0.1:8080/jobs/YOUR_JOB_ID

# (or)
Open Terminal 2 in VS Code.
cd ~/Desktop/NEXUS_Distributed_Compute_Engine/frontend


Install dependencies (only the first time, or after dependency changes):
npm install


Start the frontend:
npm run dev


Vite should display a local URL, usually:
http://localhost:5173


Open the URL printed in your terminal in Chrome.

## Testing

The project currently contains **37 tests** covering the core functionality and execution backends.

The test suite covers:

- Job creation, validation, and lifecycle management.
- Priority-based job queue behavior.
- Thread-based execution using `WorkerPool`.
- Process-based execution using `ProcessPool`.
- Worker failure detection and recovery scenarios.
- Job scheduling and executor abstraction.
- TCP client-server communication.
- Protocol message serialization and deserialization.
- Remote worker registration and job execution.
- Generic execution results and failure handling.
- Python script execution.
- Machine-learning training and inference.
- Data-processing tasks.
- Native executable execution.
- Code compilation.
- Automated testing.
- Execution of compiled programs using `WorkerPool`.

A successful test run ends with:

```text
===== ALL NEXUS TESTS PASSED =====
```

## Current Scope and Limitations

- NEXUS is currently developed for Linux/POSIX environments.
- The distributed server dispatches jobs to registered workers using an initial worker-selection mechanism.
- The implementation is not yet a production-grade cluster scheduler.
- Remote execution has been verified with `SUM_RANGE` and `PYTHON_SCRIPT` jobs; the remaining job types still require individual end-to-end TCP verification.
- MySQL persistence stores job metadata, lifecycle status, attempts, payload, output, errors, and timestamps.
- Historical jobs can be retrieved after backend restarts, but are not automatically re-enqueued.
- Automatic recovery or reassignment of jobs left in `RUNNING` status after a complete backend crash is not yet implemented.
- The HTTP API currently handles client requests sequentially.
- Running jobs cannot currently be interrupted through the cancellation endpoint.
- Authentication, encrypted network transport, and production deployment hardening are not yet implemented.
- Historical result records do not yet preserve every field available in the live execution result, such as all output-file details and execution metadata.

## Future Improvements

Possible extensions include:

- Improve worker selection and load balancing.
- Add worker health monitoring and heartbeat timeouts.
- Improve retry and reassignment policies for remote-worker failures.
- Add recovery for jobs interrupted by a complete backend crash.
- Extend persistent storage to include complete execution results and output-file metadata.
- Add pagination and filtering to historical job retrieval.
- Improve API concurrency and request handling.
- Add authentication and encrypted network communication.
- Improve monitoring and execution metrics.
- Add more comprehensive end-to-end tests for MySQL persistence and API operations.

## Author

Developed as a systems programming project using C++20, POSIX processes and threads, TCP networking, HTTP APIs, and MySQL persistence.