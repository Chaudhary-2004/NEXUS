
#ifndef JOB_QUEUE_H
#define JOB_QUEUE_H

#include "core/job.h"

#include <queue>
#include <memory>
#include <mutex>
#include <cstdint>
#include <vector>
#include <string>
#include <cstddef>
struct QueueEntry
{
    std::shared_ptr<Job> job;
    uint64_t sequence;
};

struct JobComparator
{
    bool operator()(const QueueEntry& a,
                    const QueueEntry& b) const;
};

class JobQueue
{
private:
    std::priority_queue<
        QueueEntry,
        std::vector<QueueEntry>,
        JobComparator
    > jobs;

    mutable std::mutex queue_mutex;
    uint64_t next_sequence = 0;

public:
    void push(std::shared_ptr<Job> job);

    std::shared_ptr<Job> try_pop();

    size_t size() const;

    bool empty() const;

    bool cancel_job(const std::string& job_id);
};

#endif
