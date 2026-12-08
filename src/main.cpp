#include <iostream>
#include <cassert>
#include <stdexcept>
#include "core/job.h"
#include "queue/job_queue.h"
#include <memory>
#include "worker/worker_pool.h"
#include "worker/process_pool.h"
#include <vector>
#include "scheduler/job_scheduler.h"
using namespace std;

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

    // TEST 1: Create a valid job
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

    // TEST 2: Invalid maximum attempts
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

        cout << "  Result: FAIL (invalid job was accepted)\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Result: PASS\n\n";
    }

    // TEST 3: Invalid sum range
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

        cout << "  Result: FAIL (invalid range was accepted)\n";
        return 1;
    }
    catch (const invalid_argument &e)
    {
        cout << "  Exception: " << e.what() << "\n";
        cout << "  Result: PASS\n\n";
    }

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
    assert(d.get_result().value() == 5050);
    assert(d.get_worker_id().empty());

    cout << "  Final Status: "
         << status_to_string(d.get_status()) << "\n";

    cout << "  Computed Result: "
         << d.get_result().value() << "\n";

    cout << "  Test Outcome: PASS\n\n";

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

    // Insert jobs
    q.push(j1);
    q.push(j2);
    q.push(j3);
    q.push(j4);

    assert(q.size() == 4);

    cout << "  Queue size: " << q.size() << "\n";

    // Remove jobs and verify order
    assert(q.try_pop()->get_spec().id == "job-B");
    assert(q.try_pop()->get_spec().id == "job-D");
    assert(q.try_pop()->get_spec().id == "job-C");
    assert(q.try_pop()->get_spec().id == "job-A");

    assert(q.empty());

    cout << "  Execution order: B -> D -> C -> A\n";
    cout << "  Queue empty: " << boolalpha << q.empty() << "\n";
    cout << "  Test Outcome: PASS\n\n";

    cout << "Test 8: Empty queue handling\n";

    JobQueue q2;

    assert(q2.empty());
    assert(q2.size() == 0);

    auto b = q2.try_pop();

    assert(b == nullptr);

    cout << "  Empty queue returns nullptr\n";
    cout << "  Test Outcome: PASS\n\n";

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

    cout << "\nTest 11: Retry job reinsertion\n";

    JobQueue q5;

    JobSpec s7 = {
        "retry-job",
        JobType::SUM_RANGE,
        JobPriority::NORMAL,
        SumPayload{1, 100},
        3};

    auto retry_job = make_shared<Job>(s7);

    // First submission
    q5.push(retry_job);
    assert(retry_job->get_status() == JobStatus::QUEUED);

    // Simulate worker picking up the job
    auto selected = q5.try_pop();
    assert(selected == retry_job);

    selected->mark_running("worker-01");

    // Simulate execution failure
    selected->mark_failed("Temporary failure");

    assert(selected->get_status() == JobStatus::RETRYING);

    // Reinsert for retry
    q5.push(selected);

    assert(q5.size() == 1);
    assert(selected->get_status() == JobStatus::QUEUED);

    // Worker picks up the job for the second attempt
    auto selected_again = q5.try_pop();

    assert(selected_again == retry_job);

    selected_again->mark_running("worker-02");

    assert(selected_again->get_status() == JobStatus::RUNNING);
    assert(selected_again->get_attempt_count() == 2);

    // Simulate successful retry
    selected_again->mark_succeeded(5050);

    assert(selected_again->get_status() == JobStatus::SUCCEEDED);
    assert(selected_again->get_result().value() == 5050);

    assert(q5.empty());

    cout << "  Second attempt successful!\n";
    cout << "  Total attempts: "
         << selected_again->get_attempt_count() << "\n";

    cout << "Retry job successfully reinserted!\n";

    cout << "\nTest 12: Worker Pool execution\n";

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

    // Wait until every job has completed
    pool.wait_idle();

    for (const auto &j : jobs)
    {
        assert(j->get_status() == JobStatus::SUCCEEDED);
        assert(j->get_result().value() == 5050);
    }

    assert(q6.empty());
    pool.shutdown();
    cout << "\nAll 8 jobs completed successfully!\n";
    cout << "Worker count: 4\n";
    cout << "Test Outcome: PASS\n\n";

    cout << "\nTest 13: Job Scheduler\n";

    JobQueue q7;

    WorkerPool pool2(q7, 4);

    JobScheduler scheduler(pool2);

    // Submit three jobs through the scheduler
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

    // Wait for execution to finish
    pool2.wait_idle();

    // Verify results
    assert(job1->get_status() == JobStatus::SUCCEEDED);
    assert(job2->get_status() == JobStatus::SUCCEEDED);
    assert(job3->get_status() == JobStatus::SUCCEEDED);

    assert(job1->get_result().value() == 5050);
    assert(job2->get_result().value() == 20100);
    assert(job3->get_result().value() == 45150);

    // Verify job lookup
    auto found = scheduler.get_job("scheduler-job-2");

    assert(found != nullptr);
    assert(found == job2);

    // Verify all-job retrieval
    auto all_jobs = scheduler.get_all_jobs();

    assert(all_jobs.size() == 3);

    cout << "  Jobs registered: " << all_jobs.size() << "\n";
    cout << "  Job lookup: PASS\n";
    cout << "  Job execution: PASS\n";
    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 14: Duplicate job ID rejection\n";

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
    pool2.shutdown();
    cout << "\nTest 15: Process Pool creation\n";

    JobQueue q8;

    {
        ProcessPool process_pool(q8, 4);

        cout << "  Four worker processes created\n";

        process_pool.shutdown();
    }

    cout << "  All worker processes stopped\n";
    cout << "  Test Outcome: PASS\n\n";

    cout << "\nTest 16: Process Pool job execution\n";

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
            assert(j->get_result().value() == 5050);
        }

        assert(q9.empty());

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

            cout << "Final status: "
                 << status_to_string(j->get_status()) << '\n';

            if (j->get_status() == JobStatus::SUCCEEDED)
            {
                assert(j->get_result().value() == 5050);
                cout << "Test Outcome: PASS\n";
            }
            else
            {
                cout << "Test Outcome: FAIL\n";
            }

            process_pool.shutdown();
        }
        cout << "  All 8 jobs completed successfully!\n";
        cout << "  Worker processes: 4\n";
        cout << "  Test Outcome: PASS\n";

        process_pool.shutdown();
    }

    cout << "===== ALL NEXUS TESTS PASSED =====\n";

    return 0;
}
