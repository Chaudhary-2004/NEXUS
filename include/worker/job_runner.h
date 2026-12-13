
#ifndef JOB_RUNNER_H
#define JOB_RUNNER_H

#include "core/job.h"
#include "core/job_result.h"

JobExecutionResult run_job(
    JobType type,
    const JobPayload &payload
);

#endif
