
#include <iostream>
#include <memory>

#include "core/job.h"
#include "queue/job_queue.h"

using namespace std;

int main()
{
    JobQueue queue;

    // Create a test job
    JobSpec spec{
        "cancel-test",
        JobType::SUM_RANGE,
        JobPriority::NORMAL,
        SumPayload{1, 100},
        3
    };

    auto job = make_shared<Job>(spec);

    // Submit job directly to the queue
    queue.push(job);

    cout << "Before cancellation: "
         << static_cast<int>(job->get_status()) << '\n';

    // Cancel the queued job
    bool cancelled = queue.cancel_job("cancel-test");

    cout << "Cancellation successful: "
         << boolalpha << cancelled << '\n';

    cout << "After cancellation: "
         << static_cast<int>(job->get_status()) << '\n';

    // Pop the cancelled entry (tombstone)
    auto popped = queue.try_pop();

    cout << "Job still in queue: "
         << boolalpha << (popped != nullptr) << '\n';

    cout << "Final status: "
         << static_cast<int>(job->get_status()) << '\n';

    return 0;
}

