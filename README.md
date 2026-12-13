<<<<<<< HEAD
NEXUS (Networked Execution and Unified Scheduling)
=======
# NEXUS Distributed Compute Engine

NEXUS is a C++20 distributed job execution system. It is designed to
execute jobs locally using worker threads or worker processes, and
remotely through TCP-connected workers.

## Features

-   **Job management:** Jobs have an ID, type, priority, payload,
    status, attempt count, and result/error information.
-   **Priority queue:** Jobs are queued according to their priority.
-   **Thread-based execution:** A `WorkerPool` executes jobs using
    multiple threads.
-   **Process-based execution:** A `ProcessPool` executes jobs in
    separate processes and monitors workers for failures.
-   **Crash recovery:** The process pool can detect a worker-process
    failure and recover/retry its assigned work.
-   **Executor abstraction:** `JobExecutor` provides a common interface
    for the local execution backends.
-   **TCP communication:** A TCP client and server provide communication
    between the distributed server and remote workers.
-   **Network protocol:** Messages use a common header and typed message
    payloads.
-   **Serialization:** Worker registrations, job assignments, and job
    results can be serialized and deserialized for network transmission.
-   **Remote workers:** Remote workers register with the server, receive
    assigned jobs, execute them, and return results.
-   **Graceful shutdown:** Worker and server shutdown paths close
    sockets and join their threads.

## Project structure

``` text
NEXUS_Distributed_Compute_Engine/
├── include/
│   ├── core/          # Job definitions
│   ├── queue/         # Job queue declarations
│   ├── scheduler/     # Scheduler declarations
│   ├── worker/        # Executor and worker-pool declarations
│   └── network/       # TCP, protocol, remote-worker and server declarations
├── src/
│   ├── core/          # Job implementation
│   ├── queue/         # Job queue implementation
│   ├── scheduler/     # Scheduler implementation
│   ├── worker/        # Thread/process execution implementations
│   └── network/       # Networking and distributed execution implementations
├── tests/             # Test-related files
├── main.cpp           # Test/demo entry point
├── Makefile
└── README.md
```

## Current job type

The current implementation supports `SUM_RANGE` jobs. A job contains a
start and end value, and the worker calculates the sum of the inclusive
range.

For example:

``` text
SUM_RANGE(1, 100) = 5050
```

The protocol and job structures currently reflect this supported job
type. Additional job types can be introduced by extending the job
payloads, execution logic, and serialization.

## Build requirements

-   Linux
-   A C++ compiler with C++20 support (for example, `g++`)
-   GNU Make
-   POSIX threads and sockets (provided by the Linux environment)

## Build

From the project root:

``` bash
make
```

The Makefile compiles the source files and creates:

``` text
build/nexus
```

To remove generated build files:

``` bash
make clean
```

## Run

Run the test/demo executable:

``` bash
./build/nexus
```

Or use the Makefile target:

``` bash
make run
```

The current test suite contains 23 tests covering job validation and
lifecycle, queue behavior, thread/process execution, process recovery,
TCP communication, protocol serialization, remote worker registration,
and remote job execution.

A successful run ends with:

``` text
===== ALL NEXUS TESTS PASSED =====
```

## Distributed execution flow

At a high level, remote execution follows this sequence:

1.  The distributed server starts and listens on its configured TCP
    port.
2.  A remote worker connects to the server.
3.  The worker sends a registration message containing its worker ID.
4.  The server validates the registration and replies with a
    registration acknowledgement.
5.  The server assigns a job to a registered worker.
6.  The worker receives and deserializes the job assignment.
7.  The worker executes the job.
8.  The worker serializes and sends the job result to the server.
9.  The server matches the result to the active job and updates the
    original job's status and result.

The protocol defines message types for registration, registration
acknowledgement, job assignment, job result, heartbeat, shutdown, and
errors.

## Architecture overview

``` text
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

`WorkerPool`, `ProcessPool`, and `DistributedServer` provide different
execution backends through the `JobExecutor` interface. The distributed
backend communicates with remote workers over TCP.

## Notes and current scope

-   The current remote execution path supports the implemented
    `SUM_RANGE` job type.
-   The server currently dispatches a job to a selected registered
    worker; this is an initial distributed execution implementation
    rather than a production-grade cluster scheduler.
-   The project is currently focused on its Linux/POSIX environment.
-   Authentication, encrypted transport, persistent job storage, and
    production deployment hardening are not claimed as implemented
    features.

## Future improvements

Possible extensions include:

-   Add more job types and payload formats.
-   Improve worker selection and load balancing.
-   Add worker health monitoring and heartbeat timeouts.
-   Add retry and reassignment policies for remote-worker failures.
-   Add authentication and encrypted network communication.
-   Add persistent job metadata and result storage.
-   Build a user interface for submitting jobs and monitoring workers.

## Author

Developed as a systems programming project using C++20, POSIX
processes/threads, and TCP networking.
>>>>>>> a2d1dc7 (Implement distributed job execution and generic job results)
