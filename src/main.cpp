
#include <iostream>
#include <cassert>
#include <stdexcept>
#include <memory>
#include <vector>
#include "network/distributed_server.h"
#include "network/tcp_server.h"
#include "network/tcp_client.h"

#include <chrono>
#include <thread>
#include "network/protocol.h"
#include "network/remote_worker.h"

#include "network/tcp_server.h"
#include "network/tcp_client.h"
#include "network/distributed_server.h"
#include "network/remote_worker.h"

#include <sys/socket.h>
#include <unistd.h>
#include "core/job.h"
#include "queue/job_queue.h"
#include "worker/worker_pool.h"
#include "worker/process_pool.h"
#include "scheduler/job_scheduler.h"

using namespace std;

// Convert JobStatus enum into readable strings
string status_to_string(JobStatus s)
{
    switch (s)
    {
    case JobStatus::SUBMITTED:
        return "SUBMITTED";
    case JobStatus::QUEUED:
        return "QUEUED";
    case JobStatus::RUNNING:
        return "RUNNING";
    case JobStatus::RETRYING:
        return "RETRYING";
    case JobStatus::SUCCEEDED:
        return "SUCCEEDED";
    case JobStatus::FAILED:
        return "FAILED";
    case JobStatus::CANCELLED:
        return "CANCELLED";
    }

    return "UNKNOWN";
}

int main()
{
    cout << "===== NEXUS JOB COMPONENT TEST =====\n\n";

    // =========================================
    // TEST 1: Valid Job Creation
    // =========================================

    SumPayload p = {1, 100};

    JobSpec s = {
        "job-001",
        JobType::SUM_RANGE,
        JobPriority::HIGH,
        p,
        3};

    Job a(s);

    cout << "Test 1: Valid job creation\n";

    assert(a.get_spec().id == "job-001");
    assert(a.get_spec().max_attempts == 3);
    assert(a.get_status() == JobStatus::SUBMITTED);
    assert(a.get_attempt_count() == 0);

    cout << "  Job ID: " << a.get_spec().id << "\n";
    cout << "  Priority: HIGH\n";
    cout << "  Status: " << status_to_string(a.get_status()) << "\n";
    cout << "  Attempts: " << a.get_attempt_count() << "\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 2: Invalid Maximum Attempts
    // =========================================

    cout << "Test 2: Reject invalid maximum attempts\n";

    try
    {
        JobSpec s2 = {
            "job-002",
            JobType::SUM_RANGE,
            JobPriority::NORMAL,
            SumPayload{1, 10},
            0};

        Job b(s2);

        cout << "  Result: FAIL\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Result: PASS\n\n";
    }

    // =========================================
    // TEST 3: Invalid Sum Range
    // =========================================

    cout << "Test 3: Reject invalid sum range\n";

    try
    {
        JobSpec s3 = {
            "job-003",
            JobType::SUM_RANGE,
            JobPriority::LOW,
            SumPayload{100, 1},
            3};

        Job c(s3);

        cout << "  Result: FAIL\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Result: PASS\n\n";
    }

    // =========================================
    // TEST 4: Successful Job Execution
    // =========================================

    cout << "Test 4: Successful job execution\n";

    JobSpec s4 = {
        "job-004",
        JobType::SUM_RANGE,
        JobPriority::HIGH,
        SumPayload{1, 100},
        3};

    Job d(s4);

    d.mark_queued();
    assert(d.get_status() == JobStatus::QUEUED);

    d.mark_running("worker-01");
    assert(d.get_status() == JobStatus::RUNNING);
    assert(d.get_attempt_count() == 1);

    d.mark_succeeded(5050);

    assert(d.get_status() == JobStatus::SUCCEEDED);
    assert(d.get_result().has_value());
    assert(d.get_result()->numeric_result.value() == 5050);
    assert(d.get_worker_id() == "worker-01");

    cout << "  Final Status: "
         << status_to_string(d.get_status()) << "\n";

    cout << "  Computed Result: "
         << d.get_result()->numeric_result.value() << "\n";

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 5: Job Retry Mechanism
    // =========================================

    cout << "Test 5: Job retry mechanism\n";

    JobSpec s5 = {
        "job-005",
        JobType::SUM_RANGE,
        JobPriority::NORMAL,
        SumPayload{1, 100},
        2};

    Job e(s5);

    e.mark_queued();
    e.mark_running("worker-01");

    e.mark_failed("Worker execution failed");

    assert(e.get_status() == JobStatus::RETRYING);
    assert(e.get_attempt_count() == 1);

    e.mark_queued();
    e.mark_running("worker-02");

    assert(e.get_attempt_count() == 2);

    e.mark_failed("Second execution failed");

    assert(e.get_status() == JobStatus::FAILED);

    cout << "  Final Status: "
         << status_to_string(e.get_status()) << "\n";

    cout << "  Attempts: "
         << e.get_attempt_count() << "\n";

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 6: Job Cancellation
    // =========================================

    cout << "Test 6: Job cancellation\n";

    JobSpec s6 = {
        "job-006",
        JobType::SUM_RANGE,
        JobPriority::LOW,
        SumPayload{1, 50},
        3};

    Job f(s6);

    f.mark_cancelled();

    assert(f.get_status() == JobStatus::CANCELLED);

    cout << "  Final Status: "
         << status_to_string(f.get_status()) << "\n";

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 7: Priority Queue Ordering
    // =========================================

    cout << "Test 7: Priority Queue ordering\n";

    JobQueue q;

    auto j1 = make_shared<Job>(JobSpec{
        "job-A", JobType::SUM_RANGE, JobPriority::LOW,
        SumPayload{1, 10}, 3});

    auto j2 = make_shared<Job>(JobSpec{
        "job-B", JobType::SUM_RANGE, JobPriority::HIGH,
        SumPayload{1, 20}, 3});

    auto j3 = make_shared<Job>(JobSpec{
        "job-C", JobType::SUM_RANGE, JobPriority::NORMAL,
        SumPayload{1, 30}, 3});

    auto j4 = make_shared<Job>(JobSpec{
        "job-D", JobType::SUM_RANGE, JobPriority::HIGH,
        SumPayload{1, 40}, 3});

    q.push(j1);
    q.push(j2);
    q.push(j3);
    q.push(j4);

    assert(q.size() == 4);

    cout << "  Queue size: " << q.size() << "\n";

    assert(q.try_pop()->get_spec().id == "job-B");
    assert(q.try_pop()->get_spec().id == "job-D");
    assert(q.try_pop()->get_spec().id == "job-C");
    assert(q.try_pop()->get_spec().id == "job-A");

    assert(q.empty());

    cout << "  Execution order: B -> D -> C -> A\n";
    cout << "  Queue empty: " << boolalpha << q.empty() << "\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 8: Empty Queue Handling
    // =========================================

    cout << "Test 8: Empty queue handling\n";

    JobQueue q2;

    assert(q2.empty());
    assert(q2.size() == 0);

    auto b = q2.try_pop();

    assert(b == nullptr);

    cout << "  Empty queue returns nullptr\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 9: Null Job Rejection
    // =========================================

    cout << "Test 9: Null job rejection\n";

    try
    {
        JobQueue q3;
        q3.push(nullptr);

        cout << "  Test Outcome: FAIL\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Test Outcome: PASS\n\n";
    }

    // =========================================
    // TEST 10: Invalid State Rejection
    // =========================================

    cout << "Test 10: Invalid state rejection\n";

    JobQueue q4;

    auto j = make_shared<Job>(JobSpec{
        "job-invalid",
        JobType::SUM_RANGE,
        JobPriority::HIGH,
        SumPayload{1, 100},
        3});

    j->mark_queued();
    j->mark_running("worker-01");
    j->mark_succeeded(5050);

    try
    {
        q4.push(j);

        cout << "  Test Outcome: FAIL\n";
        return 1;
    }
    catch (const logic_error &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Test Outcome: PASS\n\n";
    }

    // =========================================
    // TEST 11: Retry Job Reinsertion
    // =========================================

    cout << "Test 11: Retry job reinsertion\n";

    JobQueue q5;

    JobSpec s7 = {
        "retry-job",
        JobType::SUM_RANGE,
        JobPriority::NORMAL,
        SumPayload{1, 100},
        3};

    auto retry_job = make_shared<Job>(s7);

    q5.push(retry_job);

    assert(retry_job->get_status() == JobStatus::QUEUED);

    auto selected = q5.try_pop();

    assert(selected == retry_job);

    selected->mark_running("worker-01");
    selected->mark_failed("Temporary failure");

    assert(selected->get_status() == JobStatus::RETRYING);

    q5.push(selected);

    assert(q5.size() == 1);
    assert(selected->get_status() == JobStatus::QUEUED);

    auto selected_again = q5.try_pop();

    assert(selected_again == retry_job);

    selected_again->mark_running("worker-02");

    assert(selected_again->get_status() == JobStatus::RUNNING);
    assert(selected_again->get_attempt_count() == 2);

    selected_again->mark_succeeded(5050);

    assert(selected_again->get_status() == JobStatus::SUCCEEDED);
    assert(selected_again->get_result()->numeric_result.value() == 5050);

    assert(q5.empty());

    cout << "  Second attempt successful!\n";
    cout << "  Total attempts: "
         << selected_again->get_attempt_count() << "\n";

    cout << "  Retry job successfully reinserted!\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 12: Worker Pool Execution
    // =========================================

    cout << "Test 12: Worker Pool execution\n";

    JobQueue q6;

    WorkerPool pool(q6, 4);

    vector<shared_ptr<Job>> jobs;

    for (int i = 1; i <= 8; i++)
    {
        JobSpec s = {
            "pool-job-" + to_string(i),
            JobType::SUM_RANGE,
            JobPriority::NORMAL,
            SumPayload{1, 100},
            3};

        auto j = make_shared<Job>(s);

        jobs.push_back(j);
        pool.submit(j);
    }

    pool.wait_idle();

    for (const auto &j : jobs)
    {
        assert(j->get_status() == JobStatus::SUCCEEDED);
        assert(j->get_result()->numeric_result.value() == 5050);
    }

    assert(q6.empty());

    pool.shutdown();

    cout << "  All 8 jobs completed successfully!\n";
    cout << "  Worker count: 4\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 13: Job Scheduler with WorkerPool
    // =========================================

    cout << "Test 13: Job Scheduler\n";

    JobQueue q7;

    WorkerPool pool2(q7, 4);

    JobScheduler scheduler(pool2);

    JobSpec s8 = {
        "scheduler-job-1",
        JobType::SUM_RANGE,
        JobPriority::HIGH,
        SumPayload{1, 100},
        3};

    JobSpec s9 = {
        "scheduler-job-2",
        JobType::SUM_RANGE,
        JobPriority::NORMAL,
        SumPayload{1, 200},
        3};

    JobSpec s10 = {
        "scheduler-job-3",
        JobType::SUM_RANGE,
        JobPriority::LOW,
        SumPayload{1, 300},
        3};

    auto job1 = scheduler.submit_job(s8);
    auto job2 = scheduler.submit_job(s9);
    auto job3 = scheduler.submit_job(s10);

    scheduler.wait_idle();
    assert(job1->get_status() == JobStatus::SUCCEEDED);
    assert(job2->get_status() == JobStatus::SUCCEEDED);
    assert(job3->get_status() == JobStatus::SUCCEEDED);

    assert(job1->get_result()->numeric_result.value() == 5050);
    assert(job2->get_result()->numeric_result.value() == 20100);
    assert(job3->get_result()->numeric_result.value() == 45150);

    auto found = scheduler.get_job("scheduler-job-2");

    assert(found != nullptr);
    assert(found == job2);

    auto all_jobs = scheduler.get_all_jobs();

    assert(all_jobs.size() == 3);

    cout << "  Jobs registered: " << all_jobs.size() << "\n";
    cout << "  Job lookup: PASS\n";
    cout << "  Job execution: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 14: Duplicate Job ID Rejection
    // =========================================

    cout << "Test 14: Duplicate job ID rejection\n";

    try
    {
        scheduler.submit_job(s8);

        cout << "  Test Outcome: FAIL\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Test Outcome: PASS\n\n";
    }

    scheduler.shutdown();

    // =========================================
    // TEST 15: Process Pool Creation
    // =========================================

    cout << "Test 15: Process Pool creation\n";

    JobQueue q8;

    {
        ProcessPool process_pool(q8, 4);

        cout << "  Four worker processes created\n";

        process_pool.shutdown();
    }

    cout << "  All worker processes stopped\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 16: Process Pool Job Execution
    // =========================================

    cout << "Test 16: Process Pool job execution\n";

    JobQueue q9;

    vector<shared_ptr<Job>> process_jobs;

    {
        ProcessPool process_pool(q9, 4);

        for (int i = 1; i <= 8; i++)
        {
            JobSpec s = {
                "process-job-" + to_string(i),
                JobType::SUM_RANGE,
                JobPriority::NORMAL,
                SumPayload{1, 100},
                3};

            auto j = make_shared<Job>(s);

            process_jobs.push_back(j);
            process_pool.submit(j);
        }

        process_pool.wait_idle();

        for (const auto &j : process_jobs)
        {
            assert(j->get_status() == JobStatus::SUCCEEDED);
            assert(j->get_result()->numeric_result.value() == 5050);
        }

        assert(q9.empty());

        cout << "  All 8 jobs completed successfully!\n";
        cout << "  Worker processes: 4\n";
        cout << "  Test Outcome: PASS\n";

        process_pool.shutdown();
    }

    // =========================================
    // TEST 17: Worker Crash Recovery
    // =========================================

    cout << "\nTest 17: Worker crash recovery\n";

    JobQueue q10;

    {
        ProcessPool process_pool(q10, 4);

        JobSpec s = {
            "crash-test-job",
            JobType::SUM_RANGE,
            JobPriority::HIGH,
            SumPayload{1, 100},
            3};

        auto j = make_shared<Job>(s);

        process_pool.submit(j);

        process_pool.wait_idle();

        cout << "  Final status: "
             << status_to_string(j->get_status()) << "\n";

        if (j->get_status() == JobStatus::SUCCEEDED)
        {
            assert(j->get_result()->numeric_result.value() == 5050);
            cout << "  Test Outcome: PASS\n";
        }
        else
        {
            cout << "  Test Outcome: FAIL\n";
            process_pool.shutdown();
            return 1;
        }

        process_pool.shutdown();
    }

    // =========================================
    // TEST 18: Job Scheduler with ProcessPool
    // =========================================

    cout << "\nTest 18: Job Scheduler with ProcessPool\n";

    JobQueue q11;

    {
        ProcessPool process_pool(q11, 4);

        JobScheduler scheduler(process_pool);

        JobSpec s11 = {
            "process-scheduler-1",
            JobType::SUM_RANGE,
            JobPriority::HIGH,
            SumPayload{1, 100},
            3};

        JobSpec s12 = {
            "process-scheduler-2",
            JobType::SUM_RANGE,
            JobPriority::NORMAL,
            SumPayload{1, 200},
            3};

        auto job1 = scheduler.submit_job(s11);
        auto job2 = scheduler.submit_job(s12);

        scheduler.wait_idle();
        assert(job1->get_status() == JobStatus::SUCCEEDED);
        assert(job2->get_status() == JobStatus::SUCCEEDED);

        assert(job1->get_result()->numeric_result.value() == 5050);
        assert(job2->get_result()->numeric_result.value() == 20100);

        auto found = scheduler.get_job("process-scheduler-1");

        assert(found != nullptr);
        assert(found == job1);

        auto all_jobs = scheduler.get_all_jobs();

        assert(all_jobs.size() == 2);

        cout << "  Jobs registered: " << all_jobs.size() << "\n";
        cout << "  Job lookup: PASS\n";
        cout << "  Process execution: PASS\n";
        cout << "  Test Outcome: PASS\n";

        scheduler.shutdown();
    }

    // =========================================
    // TEST 19: Network Protocol
    // =========================================

    cout << "\nTest 19: Network protocol\n";

    int sockets[2];

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == -1)
    {
        throw runtime_error("Socket pair creation failed");
    }

    vector<uint8_t> payload = {10, 20, 30, 40, 50};

    send_message(sockets[0], MessageType::HEARTBEAT, payload);

    NetworkMessage received = receive_message(sockets[1]);

    assert(received.type == MessageType::HEARTBEAT);
    assert(received.payload == payload);

    cout << "  Message type: HEARTBEAT\n";
    cout << "  Payload transmission: PASS\n";
    cout << "  Test Outcome: PASS\n";

    close(sockets[0]);
    close(sockets[1]);

    // =========================================
    // ALL TESTS COMPLETED
    // =========================================

    // =========================================
    // TEST 20: TCP Client-Server Communication
    // =========================================

    cout << "\nTest 20: TCP client-server communication\n";

    TCPServer server(8080);

    server.start();

    thread server_thread([&]()
                         {
    try
    {
        int client_fd = server.accept_connection();

        NetworkMessage received = receive_message(client_fd);

        assert(received.type == MessageType::JOB_ASSIGN);

        vector<uint8_t> expected_payload = {10, 20, 30, 40, 50};

        assert(received.payload == expected_payload);

        vector<uint8_t> response_payload = {1};

        send_message(client_fd, MessageType::REGISTER_ACK,
                     response_payload);

        close(client_fd);
    }
    catch (const exception& e)
    {
        cerr << "Server thread error: " << e.what() << "\n";
    } });

    try
    {
        TCPClient client;

        client.connect_to_server("127.0.0.1", 8080);

        vector<uint8_t> payload = {10, 20, 30, 40, 50};

        send_message(client.get_socket(), MessageType::JOB_ASSIGN, payload);

        NetworkMessage response = receive_message(client.get_socket());

        assert(response.type == MessageType::REGISTER_ACK);
        assert(response.payload == vector<uint8_t>{1});

        client.disconnect();

        cout << "  TCP connection: PASS\n";
        cout << "  Job message transmission: PASS\n";
        cout << "  Server response: PASS\n";
        cout << "  Test Outcome: PASS\n";
    }
    catch (...)
    {
        server.stop();

        if (server_thread.joinable())
            server_thread.join();

        throw;
    }

    if (server_thread.joinable())
        server_thread.join();

    server.stop();

    cout << "\nTest 21: Serialization and deserialization\n";

    // Registration round trip
    WorkerRegistration reg{"worker-1"};

    auto reg_data = serialize_registration(reg);
    auto reg_copy = deserialize_registration(reg_data);

    assert(reg_copy.worker_id == reg.worker_id);

    cout << "  Worker registration round trip: PASS\n";

    // Job assignment round trip
    JobAssignment job{};

    job.job_id = "job-101";
    job.job_type = JobType::SUM_RANGE;
    job.priority = JobPriority::HIGH;
    job.payload = SumPayload{1, 100};
    job.max_attempts = 3;
    job.attempt_count = 1;

    auto job_data = serialize_job_assignment(job);
    auto job_copy = deserialize_job_assignment(job_data);

    assert(job_copy.job_id == job.job_id);
    assert(job_copy.job_type == job.job_type);
    assert(job_copy.priority == job.priority);
    const SumPayload *original =
        get_if<SumPayload>(&job.payload);

    const SumPayload *copied =
        get_if<SumPayload>(&job_copy.payload);

    assert(original != nullptr);
    assert(copied != nullptr);

    assert(copied->start == original->start);
    assert(copied->end == original->end);
    assert(job_copy.max_attempts == job.max_attempts);
    assert(job_copy.attempt_count == job.attempt_count);

    cout << "  Job assignment round trip: PASS\n";
    // Job result round trip
    JobResult result;

    result.job_id = "test-job";

    result.result.exit_code = 0;
    result.result.numeric_result = 5050;
    result.result.output = "";
    result.result.standard_error = "";
    result.result.error = "";

    auto result_data = serialize_job_result(result);
    auto result_copy = deserialize_job_result(result_data);

    assert(result_copy.job_id == result.job_id);

    assert(result_copy.result.exit_code ==
           result.result.exit_code);

    assert(result_copy.result.numeric_result ==
           result.result.numeric_result);

    assert(result_copy.result.output ==
           result.result.output);

    assert(result_copy.result.standard_error ==
           result.result.standard_error);

    assert(result_copy.result.error ==
           result.result.error);

    assert(result_copy.result.output_files ==
           result.result.output_files);
    cout << "  Job result round trip: PASS\n";

    // =========================================
    // TEST 22: Remote Worker Registration
    // =========================================

    cout << "\nTest 22: Remote worker registration\n";

    DistributedServer distributed_server(8081);

    distributed_server.start();

    RemoteWorker remote_worker("remote-worker-1");

    remote_worker.connect_to_server("127.0.0.1", 8081);

    remote_worker.register_worker();

    // Allow the server's handler thread to update the registry.
    for (int i = 0; i < 100; i++)
    {
        if (distributed_server.get_worker_count() == 1)
            break;

        this_thread::sleep_for(chrono::milliseconds(10));
    }

    assert(distributed_server.get_worker_count() == 1);

    cout << "  Worker registration: PASS\n";
    cout << "  Registered workers: "
         << distributed_server.get_worker_count() << "\n";

    remote_worker.disconnect();

    // Allow the server to process the disconnection.
    for (int i = 0; i < 100; i++)
    {
        if (distributed_server.get_worker_count() == 0)
            break;

        this_thread::sleep_for(chrono::milliseconds(10));
    }

    assert(distributed_server.get_worker_count() == 0);

    distributed_server.stop();

    cout << "  Worker disconnection: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 23: Remote Job Execution
    // =========================================

    cout << "\nTest 23: Remote job execution\n";

    DistributedServer distributed_server2(8082);
    distributed_server2.start();

    RemoteWorker worker("remote-worker-2");

    worker.connect_to_server("127.0.0.1", 8082);
    worker.register_worker();

    thread worker_thread([&]()
                         { worker.run(); });

    // Wait until registration is complete.
    for (int i = 0; i < 100; i++)
    {
        if (distributed_server2.get_worker_count() == 1)
            break;

        this_thread::sleep_for(chrono::milliseconds(10));
    }

    assert(distributed_server2.get_worker_count() == 1);

    JobSpec remote_spec = {
        "remote-job-1",
        JobType::SUM_RANGE,
        JobPriority::HIGH,
        SumPayload{1, 100},
        3};

    auto remote_job = make_shared<Job>(remote_spec);

    distributed_server2.dispatch_job(
        "remote-worker-2",
        remote_job);

    // Wait for the remote job to finish.
    for (int i = 0; i < 100; i++)
    {
        if (remote_job->get_status() == JobStatus::SUCCEEDED ||
            remote_job->get_status() == JobStatus::FAILED)
            break;

        this_thread::sleep_for(chrono::milliseconds(50));
    }

    // Verify the original Job object was updated.
    assert(remote_job->get_status() == JobStatus::SUCCEEDED);
    assert(remote_job->get_result().has_value());
    assert(remote_job->get_result()->numeric_result.value() == 5050);

    cout << "  Job status: "
         << status_to_string(remote_job->get_status()) << "\n";

    cout << "  Job result: "
         << remote_job->get_result()->numeric_result.value() << "\n";



    // =========================================
    // REMOTE TEST 2: PYTHON_SCRIPT
    // =========================================

    cout << "\nRemote Test: Python script execution\n";

    JobSpec python_remote_spec = {
        "remote-python-job-1",
        JobType::PYTHON_SCRIPT,
        JobPriority::HIGH,
        PythonPayload{
            "tests/test_python_job.py",
            {"NEXUS", "Distributed", "Compute"}
        },
        1
    };

    auto python_remote_job =
        make_shared<Job>(python_remote_spec);

    distributed_server2.dispatch_job(
        "remote-worker-2",
        python_remote_job
    );

    // Wait for remote execution to finish.
    for (int i = 0; i < 100; i++)
    {
        if (python_remote_job->get_status() == JobStatus::SUCCEEDED ||
            python_remote_job->get_status() == JobStatus::FAILED)
        {
            break;
        }

        this_thread::sleep_for(chrono::milliseconds(50));
    }

    // Verify the original Job object was updated.
    assert(python_remote_job->get_status() == JobStatus::SUCCEEDED);
    assert(python_remote_job->get_result().has_value());

    const auto &python_result =
        python_remote_job->get_result().value();

    assert(python_result.exit_code == 0);

    assert(
        python_result.output.find(
            "Hello from NEXUS Python Worker") != string::npos
    );

    assert(python_result.output.find("NEXUS") != string::npos);
    assert(python_result.output.find("Distributed") != string::npos);
    assert(python_result.output.find("Compute") != string::npos);

    cout << "  Job status: "
         << status_to_string(python_remote_job->get_status()) << "\n";

    cout << "  Exit code: "
         << python_result.exit_code << "\n";

    cout << "  Captured output:\n"
         << python_result.output;

    cout << "  Remote Python execution: PASS\n";

    // Stop the worker and server.
    // Stop the worker and server.
    cerr << "CLEANUP 1: Disconnecting remote worker\n";
    worker.disconnect();

    cerr << "CLEANUP 2: Waiting for worker thread\n";
    worker_thread.join();

    cerr << "CLEANUP 3: Stopping distributed server\n";
    distributed_server2.stop();

    cerr << "CLEANUP 4: Server stopped\n";

    cout << "\nTest 24: Native executable execution\n";

    JobQueue q12;

    {
        ProcessPool process_pool(q12, 2);

        JobSpec native_spec = {
            "native-job-1",
            JobType::NATIVE_EXECUTABLE,
            JobPriority::HIGH,
            NativeExecutablePayload{
                "/usr/bin/echo",
                {"Hello from NEXUS"}},
            3};

        auto native_job = make_shared<Job>(native_spec);

        process_pool.submit(native_job);

        process_pool.wait_idle();

        // Verify job execution.
        assert(native_job->get_status() == JobStatus::SUCCEEDED);
        assert(native_job->get_result().has_value());

        const auto &r = native_job->get_result().value();

        assert(r.exit_code == 0);
        assert(r.output.find("Hello from NEXUS") != string::npos);

        cout << "  Job status: "
             << status_to_string(native_job->get_status()) << "\n";

        cout << "  Exit code: "
             << r.exit_code << "\n";

        cout << "  Captured output: "
             << r.output;

        cout << "  Native executable execution: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 25: Native Executable Failure
    // =========================================

    cout << "\nTest 25: Native executable failure handling\n";

    JobQueue q13;

    {
        ProcessPool process_pool(q13, 2);

        JobSpec failed_spec = {
            "native-failed-job",
            JobType::NATIVE_EXECUTABLE,
            JobPriority::HIGH,
            NativeExecutablePayload{
                "/bin/sh",
                {"-c", "echo NEXUS_ERROR_OUTPUT; echo NEXUS_STDERR >&2; exit 7"}},
            1};

        auto failed_job = make_shared<Job>(failed_spec);

        process_pool.submit(failed_job);

        process_pool.wait_idle();

        // Verify that the job failed.
        assert(failed_job->get_status() == JobStatus::FAILED);

        // Only one attempt should have been made.
        assert(failed_job->get_attempt_count() == 1);

        cout << "  Job status: "
             << status_to_string(failed_job->get_status()) << "\n";

        cout << "  Attempts: "
             << failed_job->get_attempt_count() << "\n";

        assert(failed_job->get_result().has_value());

        const auto &r = failed_job->get_result().value();

        assert(r.exit_code == 7);
        assert(r.output.find("NEXUS_ERROR_OUTPUT") != string::npos);
        assert(r.standard_error.find("NEXUS_STDERR") != string::npos);
        assert(r.error.find("exit code 7") != string::npos);

        cout << "  Native executable failure: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 26: Python Script Execution
    // =========================================

    cout << "\nTest 26: Python script execution\n";

    JobQueue q14;

    {
        ProcessPool process_pool(q14, 2);

        JobSpec python_spec = {
            "python-job-1",
            JobType::PYTHON_SCRIPT,
            JobPriority::HIGH,
            PythonPayload{
                "tests/test_python_job.py",
                {"NEXUS", "Distributed", "Compute"}},
            3};

        auto python_job = make_shared<Job>(python_spec);

        process_pool.submit(python_job);

        process_pool.wait_idle();

        // Verify execution.
        assert(python_job->get_status() == JobStatus::SUCCEEDED);
        assert(python_job->get_result().has_value());

        const auto &r = python_job->get_result().value();

        assert(r.exit_code == 0);

        assert(
            r.output.find("Hello from NEXUS Python Worker") != string::npos);

        assert(r.output.find("NEXUS") != string::npos);
        assert(r.output.find("Distributed") != string::npos);
        assert(r.output.find("Compute") != string::npos);

        cout << "  Job status: "
             << status_to_string(python_job->get_status()) << "\n";

        cout << "  Exit code: "
             << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  Python script execution: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 27: ML Training Job Execution
    // =========================================

    cout << "\nTest 27: ML training job execution\n";

    JobQueue q15;

    {
        ProcessPool process_pool(q15, 2);

        JobSpec ml_spec = {
            "ml-training-job-1",
            JobType::ML_TRAINING,
            JobPriority::HIGH,
            MLTrainingPayload{
                "tests/test_ml_training.py",
                "dataset.csv",
                "model.pkl",
                {"epochs=10", "learning_rate=0.001"}},
            3};

        auto ml_job = make_shared<Job>(ml_spec);

        process_pool.submit(ml_job);

        process_pool.wait_idle();

        assert(ml_job->get_status() == JobStatus::SUCCEEDED);
        assert(ml_job->get_result().has_value());

        const auto &r = ml_job->get_result().value();

        assert(r.exit_code == 0);

        assert(r.output.find("NEXUS ML Training Started") != string::npos);

        assert(r.output.find("dataset.csv") != string::npos);

        assert(r.output.find("model.pkl") != string::npos);

        assert(r.output.find("epochs=10") != string::npos);

        assert(r.output.find("learning_rate=0.001") != string::npos);

        assert(r.output.find("NEXUS ML Training Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(ml_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  ML training execution: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 28: ML Inference Job Execution
    // =========================================

    cout << "\nTest 28: ML inference job execution\n";

    JobQueue q16;

    {
        ProcessPool process_pool(q16, 2);

        JobSpec inference_spec = {
            "ml-inference-job-1",
            JobType::ML_INFERENCE,
            JobPriority::HIGH,
            MLInferencePayload{
                "tests/test_ml_inference.py",
                "model.pkl",
                "input.csv"},
            3};

        auto inference_job =
            make_shared<Job>(inference_spec);

        process_pool.submit(inference_job);

        process_pool.wait_idle();

        assert(inference_job->get_status() == JobStatus::SUCCEEDED);
        assert(inference_job->get_result().has_value());

        const auto &r = inference_job->get_result().value();

        assert(r.exit_code == 0);

        assert(r.output.find("NEXUS ML Inference Started") != string::npos);

        assert(r.output.find("model.pkl") != string::npos);

        assert(r.output.find("input.csv") != string::npos);

        assert(r.output.find("[0.92, 0.87, 0.95]") != string::npos);

        assert(r.output.find("NEXUS ML Inference Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(inference_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  ML inference execution: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 29: Data Processing Job Execution
    // =========================================

    cout << "\nTest 29: Data processing job execution\n";

    JobQueue q17;

    {
        ProcessPool process_pool(q17, 2);

        JobSpec data_spec = {
            "data-processing-job-1",
            JobType::DATA_PROCESSING,
            JobPriority::HIGH,
            DataProcessingPayload{
                "tests/test_data_processing.py",
                "tests/input.csv",
                "tests/processed_output.txt"},
            3};

        auto data_job = make_shared<Job>(data_spec);

        process_pool.submit(data_job);

        process_pool.wait_idle();

        assert(data_job->get_status() == JobStatus::SUCCEEDED);
        assert(data_job->get_result().has_value());

        const auto &r = data_job->get_result().value();

        assert(r.exit_code == 0);

        assert(r.output.find("NEXUS Data Processing Started") != string::npos);

        assert(r.output.find("tests/input.csv") != string::npos);

        assert(r.output.find("tests/processed_output.txt") != string::npos);

        assert(r.output.find("Output file created: True") != string::npos);

        assert(r.output.find("NEXUS Data Processing Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(data_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  Data processing execution: PASS\n";

        process_pool.shutdown();
    }

    cout << "\nTest 30: Code compilation\n";

    JobQueue q18;

    {
        ProcessPool process_pool(q18, 2);

        JobSpec compile_spec = {
            "compile-job-1",
            JobType::CODE_COMPILATION,
            JobPriority::HIGH,
            CompilationPayload{
                "tests/sample.cpp",
                "tests/sample_program",
                "/usr/bin/g++"},
            3};

        auto compile_job = make_shared<Job>(compile_spec);

        process_pool.submit(compile_job);
        process_pool.wait_idle();

        assert(compile_job->get_status() == JobStatus::SUCCEEDED);
        assert(compile_job->get_result().has_value());

        const auto &r = compile_job->get_result().value();

        assert(r.exit_code == 0);
        assert(r.output_files.size() == 1);
        assert(r.output_files.front() == "tests/sample_program");
        assert(!compile_job->get_worker_id().empty());

        cout << "  Job status: "
             << status_to_string(compile_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";
        cout << "  Compilation: PASS\n";

        process_pool.shutdown();
    }

    // Verify that the compiled executable actually runs.
    int execution_status = system(
        "./tests/sample_program > tests/sample_output.txt");

    assert(execution_status == 0);

    cout << "  Compiled executable runs: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    // =========================================
    // TEST 31: Automated Testing
    // =========================================

    cout << "\nTest 31: Automated testing\n";

    JobQueue q19;

    {
        ProcessPool process_pool(q19, 2);

        JobSpec testing_spec = {
            "automated-testing-job-1",
            JobType::AUTOMATED_TESTING,
            JobPriority::HIGH,
            TestingPayload{
                "sh run_tests.sh",
                "tests"},
            3};

        auto testing_job = make_shared<Job>(testing_spec);

        process_pool.submit(testing_job);
        process_pool.wait_idle();

        assert(testing_job->get_status() == JobStatus::SUCCEEDED);
        assert(testing_job->get_result().has_value());

        const auto &r = testing_job->get_result().value();

        assert(r.exit_code == 0);

        assert(r.output.find("NEXUS Automated Testing Started") != string::npos);

        assert(r.output.find("sample.cpp found") != string::npos);

        assert(r.output.find("All automated checks passed") != string::npos);

        cout << "  Job status: "
             << status_to_string(testing_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  Automated testing: PASS\n";

        process_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 32: ML training using WorkerPool\n";

    JobQueue q20;

    {
        WorkerPool worker_pool(q20, 2);

        JobSpec ml_spec = {
            "worker-ml-training-job",
            JobType::ML_TRAINING,
            JobPriority::HIGH,
            MLTrainingPayload{
                "tests/test_ml_training.py",
                "dataset.csv",
                "model.pkl",
                {"epochs=10", "learning_rate=0.001"}},
            3};

        auto ml_job = make_shared<Job>(ml_spec);

        worker_pool.submit(ml_job);
        worker_pool.wait_idle();

        assert(ml_job->get_status() == JobStatus::SUCCEEDED);
        assert(ml_job->get_result().has_value());

        const auto &r = ml_job->get_result().value();

        assert(r.exit_code == 0);
        assert(r.output.find("NEXUS ML Training Started") != string::npos);
        assert(r.output.find("dataset.csv") != string::npos);
        assert(r.output.find("model.pkl") != string::npos);
        assert(r.output.find("epochs=10") != string::npos);
        assert(r.output.find("learning_rate=0.001") != string::npos);
        assert(r.output.find("NEXUS ML Training Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(ml_job->get_status()) << "\n";

        cout << "  Captured output:\n"
             << r.output;
        cout << "  ML training using WorkerPool: PASS\n";

        worker_pool.shutdown();
    }

    cout << "\nTest 33: ML inference using WorkerPool\n";

    JobQueue q21;

    {
        WorkerPool worker_pool(q21, 2);

        JobSpec inference_spec = {
            "worker-ml-inference-job",
            JobType::ML_INFERENCE,
            JobPriority::HIGH,
            MLInferencePayload{
                "tests/test_ml_inference.py",
                "model.pkl",
                "input.csv"},
            3};

        auto inference_job =
            make_shared<Job>(inference_spec);

        worker_pool.submit(inference_job);
        worker_pool.wait_idle();

        assert(inference_job->get_status() == JobStatus::SUCCEEDED);
        assert(inference_job->get_result().has_value());

        const auto &r = inference_job->get_result().value();

        assert(r.exit_code == 0);

        assert(r.output.find("NEXUS ML Inference Started") != string::npos);
        assert(r.output.find("model.pkl") != string::npos);
        assert(r.output.find("input.csv") != string::npos);
        assert(r.output.find("[0.92, 0.87, 0.95]") != string::npos);
        assert(r.output.find("NEXUS ML Inference Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(inference_job->get_status()) << "\n";

        cout << "  Captured output:\n"
             << r.output;
        cout << "  ML inference using WorkerPool: PASS\n";

        worker_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 34: Data processing using WorkerPool\n";

    JobQueue q22;

    {
        WorkerPool worker_pool(q22, 2);

        JobSpec data_spec = {
            "worker-data-processing-job",
            JobType::DATA_PROCESSING,
            JobPriority::HIGH,
            DataProcessingPayload{
                "tests/test_data_processing.py",
                "tests/input.csv",
                "tests/processed_output.txt"},
            3};

        auto data_job = make_shared<Job>(data_spec);

        worker_pool.submit(data_job);
        worker_pool.wait_idle();

        assert(data_job->get_status() == JobStatus::SUCCEEDED);
        assert(data_job->get_result().has_value());

        const auto &r = data_job->get_result().value();

        assert(r.exit_code == 0);
        assert(r.output.find("NEXUS Data Processing Started") != string::npos);
        assert(r.output.find("tests/input.csv") != string::npos);
        assert(r.output.find("tests/processed_output.txt") != string::npos);
        assert(r.output.find("Output file created: True") != string::npos);
        assert(r.output.find("NEXUS Data Processing Completed") != string::npos);

        cout << "  Job status: "
             << status_to_string(data_job->get_status()) << "\n";

        cout << "  Captured output:\n"
             << r.output;
        cout << "  Data processing using WorkerPool: PASS\n";

        worker_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 35: Code compilation using WorkerPool\n";

    JobQueue q23;

    {
        WorkerPool worker_pool(q23, 2);

        JobSpec compile_spec = {
            "worker-compile-job",
            JobType::CODE_COMPILATION,
            JobPriority::HIGH,
            CompilationPayload{
                "tests/sample.cpp",
                "tests/worker_sample_program",
                "/usr/bin/g++"},
            3};

        auto compile_job = make_shared<Job>(compile_spec);

        worker_pool.submit(compile_job);
        worker_pool.wait_idle();

        assert(compile_job->get_status() == JobStatus::SUCCEEDED);
        assert(compile_job->get_result().has_value());

        const auto &r = compile_job->get_result().value();

        assert(r.exit_code == 0);
        assert(!r.output_files.empty());
        assert(r.output_files.front() == "tests/worker_sample_program");
        assert(!compile_job->get_worker_id().empty());

        cout << "  Job status: "
             << status_to_string(compile_job->get_status()) << "\n";

        cout << "  Compilation output:\n"
             << r.output;
        cout << "  Code compilation using WorkerPool: PASS\n";

        worker_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 36: Automated testing using WorkerPool\n";

    JobQueue q24;

    {
        WorkerPool worker_pool(q24, 2);

        JobSpec testing_spec = {
            "worker-automated-testing-job",
            JobType::AUTOMATED_TESTING,
            JobPriority::HIGH,
            TestingPayload{
                "sh run_tests.sh",
                "tests"},
            3};

        auto testing_job = make_shared<Job>(testing_spec);

        worker_pool.submit(testing_job);
        worker_pool.wait_idle();

        assert(testing_job->get_status() == JobStatus::SUCCEEDED);
        assert(testing_job->get_result().has_value());

        const auto &r = testing_job->get_result().value();

        assert(r.exit_code == 0);

        assert(
            r.output.find("NEXUS Automated Testing Started") != string::npos);

        assert(r.output.find("sample.cpp found") != string::npos);

        assert(
            r.output.find("All automated checks passed") != string::npos);

        cout << "  Job status: "
             << status_to_string(testing_job->get_status()) << "\n";

        cout << "  Exit code: " << r.exit_code << "\n";

        cout << "  Captured output:\n"
             << r.output;

        cout << "  Automated testing using WorkerPool: PASS\n";

        worker_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 37: Execute compiled program using WorkerPool\n";

    JobQueue q25;

    {
        WorkerPool worker_pool(q25, 2);

        JobSpec execute_spec = {
            "worker-execute-compiled-job",
            JobType::NATIVE_EXECUTABLE,
            JobPriority::HIGH,
            NativeExecutablePayload{
                "tests/worker_sample_program",
                {}},
            3};

        auto execute_job = make_shared<Job>(execute_spec);

        worker_pool.submit(execute_job);
        worker_pool.wait_idle();

        assert(execute_job->get_status() == JobStatus::SUCCEEDED);
        assert(execute_job->get_result().has_value());

        const auto &r = execute_job->get_result().value();

        assert(r.exit_code == 0);
        assert(!execute_job->get_worker_id().empty());

        assert(
            r.output.find("Hello from NEXUS compiled program!") != string::npos);

        cout << "  Job status: "
             << status_to_string(execute_job->get_status()) << "\n";

        cout << "  Program output:\n"
             << r.output;
        cout << "  Compiled program execution: PASS\n";

        worker_pool.shutdown();
    }

    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 38: Separate stdout and stderr capture\n";

    JobQueue q26;

    {
        WorkerPool worker_pool(q26, 1);

        JobSpec capture_spec = {
            "worker-output-capture-job",
            JobType::AUTOMATED_TESTING,
            JobPriority::NORMAL,
            TestingPayload{
                "printf 'captured stdout'; printf 'captured stderr' >&2",
                "."},
            1};

        auto capture_job = make_shared<Job>(capture_spec);
        worker_pool.submit(capture_job);
        worker_pool.wait_idle();

        assert(capture_job->get_status() == JobStatus::SUCCEEDED);
        assert(capture_job->get_result().has_value());
        assert(capture_job->get_result()->exit_code == 0);
        assert(capture_job->get_result()->output == "captured stdout");
        assert(capture_job->get_result()->standard_error == "captured stderr");
        assert(!capture_job->get_result()->numeric_result.has_value());
        assert(!capture_job->get_worker_id().empty());

        worker_pool.shutdown();
    }

    cout << "  Separate stdout/stderr capture: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 39: ProcessPool captures output beyond the legacy fixed buffer\n";

    JobQueue q27;

    {
        ProcessPool process_pool(q27, 1);
        JobSpec capture_spec = {
            "process-output-capture-job",
            JobType::NATIVE_EXECUTABLE,
            JobPriority::NORMAL,
            NativeExecutablePayload{
                "/bin/sh",
                {"-c", "printf '%05000d' 0; printf '%05000d' 0 >&2"}},
            1};

        auto capture_job = make_shared<Job>(capture_spec);
        process_pool.submit(capture_job);
        process_pool.wait_idle();

        assert(capture_job->get_status() == JobStatus::SUCCEEDED);
        assert(capture_job->get_result().has_value());
        assert(capture_job->get_result()->output.size() == 5000);
        assert(capture_job->get_result()->standard_error.size() == 5000);

        process_pool.shutdown();
    }

    cout << "  Large ProcessPool output capture: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    cout << "\n===== ALL NEXUS TESTS PASSED =====\n";

    return 0;
}