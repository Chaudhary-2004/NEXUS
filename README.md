# NEXUS Distributed Compute Engine

NEXUS (Networked Execution and Unified Scheduling) is a C++20 distributed job execution system designed to execute computational tasks locally using worker threads or worker processes, and remotely through TCP-connected workers.

The system provides a unified job execution interface, priority-based scheduling, process monitoring, generic job execution results, and network-based communication between distributed workers.

## Features

- **Job Management:** Jobs contain an ID, type, priority, payload, status, attempt count, and execution result/error information.
- **Priority Queue:** Jobs are queued according to their priority.
- **Thread-Based Execution:** `WorkerPool` executes jobs concurrently using multiple worker threads.
- **Process-Based Execution:** `ProcessPool` executes jobs in separate processes and monitors workers for failures.
- **Crash Recovery:** The process pool detects worker-process failures and supports recovery and retry of assigned work.
- **Executor Abstraction:** `JobExecutor` provides a common interface for different execution backends.
- **Job Scheduling:** `JobScheduler` manages job submission, tracking, and execution through the executor interface.
- **Generic Job Execution:** A shared `JobRunner` executes different job types using a common execution interface.
- **TCP Communication:** TCP clients and servers provide communication between the distributed server and remote workers.
- **Network Protocol:** Messages use a common protocol with typed message payloads.
- **Serialization:** Worker registrations, job assignments, and generic job results can be serialized and deserialized for network transmission.
- **Remote Workers:** Remote workers register with the server, receive job assignments, execute jobs, and return results.
- **Generic Execution Results:** Results contain an exit code, separately captured standard output and standard error, execution errors, optional numeric results, and generated output-file paths.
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
│   └── network/       # TCP, protocol, server and remote worker declarations
│
├── src/
│   ├── core/          # Job implementation
│   ├── queue/         # Job queue implementation
│   ├── scheduler/     # Job scheduler implementation
│   ├── worker/        # Worker pools and job execution implementation
│   ├── network/       # Networking and distributed execution implementation
│   └── main.cpp       # Test/demo entry point
│
├── tests/             # Test scripts, sample programs and test data
│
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
             +-------------+-------------+
             |             |             |
         WorkerPool    ProcessPool  DistributedServer
          (threads)    (processes)        |
                                      TCP Server
                                          |
                               Remote Worker(s)
```

- `JobScheduler` manages job submission and tracking.
- `JobExecutor` provides a common execution interface.
- `WorkerPool` executes jobs using multiple threads.
- `ProcessPool` executes jobs using separate processes.
- `DistributedServer` dispatches jobs to remote workers through TCP.
- `RemoteWorker` receives assignments, executes jobs, and sends results back.
- `JobRunner` provides shared execution logic for the supported job types.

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

## Build Requirements

- Linux
- C++ compiler with C++20 support (for example, `g++`)
- GNU Make
- POSIX threads and sockets
- Python 3 for Python-based job execution and related tests

## Build

From the project root:

```bash
make
```

The Makefile compiles the C++ source files and creates:

```text
build/nexus
```

To remove generated build files:

```bash
make clean
```

## Run

Execute the test/demo program:

```bash
./build/nexus
```

Or use the Makefile target:

```bash
make run
```











## Running NEXUS

NEXUS consists of two independently running components:

1. **C++ Backend:** Handles job submission, scheduling, execution, and API communication.
2. **React Frontend:** Provides the web dashboard for submitting jobs and monitoring execution.

Both components must be running to use the complete web application.

### 1. Start the C++ Backend

Open a terminal in the project root directory:

```bash
cd NEXUS_Distributed_Compute_Engine
```

Build the backend:

```bash
make -j2
```

Start the NEXUS API server:

```bash
./build/nexus_api
```

The backend API runs on:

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

### 2. Start the React Frontend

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

### 3. Execution Workflow

Once both components are running:

1. Open the NEXUS dashboard in your browser.
2. Navigate to the Jobs section.
3. Click **Create Job**.
4. Select the supported job type and provide the required input.
5. Submit the job to the NEXUS backend.
6. The JobScheduler assigns the job to an available execution backend.
7. Monitor its status through the dashboard.
8. Open a completed job to inspect its execution result, standard output, standard error, exit code, and generated output files.

### 4. Service Configuration

| Component | Address | Purpose |
|---|---|---|
| C++ Backend | `localhost:8080` | HTTP API and job execution |
| React Frontend | `localhost:5173/NEXUS/` | Web dashboard |
| API Health Check | `localhost:8080/` | Verify backend availability |

The frontend communicates with the backend through the configured Vite development proxy.

### 5. Stopping NEXUS

To stop the services:

- Switch to the backend terminal and press `Ctrl + C`.
- Switch to the frontend terminal and press `Ctrl + C`.

### 6. Rebuilding the Backend

Whenever backend source files are modified, rebuild the project:

```bash
make -j2
```

Then restart the backend:

```bash
./build/nexus_api
```

Frontend changes are handled automatically by the Vite development server.

# NOTES TO RUN:
# 1) in Terminal first run  ./build/nexus_api
# 2) Open new terminal inside Frontend Folder and run  {npm run dev} cmd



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
- Remote execution has been verified with SUM_RANGE and PYTHON_SCRIPT jobs; the remaining job types still require individual end-to-end TCP verification.
- Authentication, encrypted network transport, persistent job storage, and production deployment hardening are not currently implemented.

## Future Improvements

Possible extensions include:

- Improve worker selection and load balancing.
- Add worker health monitoring and heartbeat timeouts.
- Improve retry and reassignment policies for remote-worker failures.
- Add authentication and encrypted network communication.
- Add persistent job metadata and result storage.
- Improve monitoring and execution metrics.
- Build a web-based dashboard for job submission and worker monitoring.

## Author

Developed as a systems programming project using C++20, POSIX processes and threads, and TCP networking.
