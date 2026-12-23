
import os
import sys
import json
import time
import math
import hashlib
import traceback

from concurrent.futures import ProcessPoolExecutor, as_completed


# =====================================================
# CONFIGURATION
# =====================================================

TOTAL_TASKS = 10
MAX_WORKERS = 4
MAX_RETRIES = 2
WORKLOAD_SIZE = 300_000

OUTPUT_FILE = "nexus_fault_tolerance_report.json"


# =====================================================
# SIMULATED DISTRIBUTED TASK
# =====================================================

def execute_task(args):

    task_id, attempt = args

    print(
        f"[WORKER] Task {task_id} started | Attempt {attempt}",
        flush=True
    )

    # Task 3 fails only on its first attempt.
    if task_id == 3 and attempt == 1:
        raise RuntimeError(
            "Simulated temporary worker failure"
        )

    # Task 7 always fails.
    if task_id == 7:
        raise RuntimeError(
            "Simulated permanent computation failure"
        )

    # Computational workload.
    result = 0.0

    for i in range(1, WORKLOAD_SIZE + 1):

        result += math.sqrt(i) * math.sin(i)

    checksum = hashlib.sha256(
        str(result).encode()
    ).hexdigest()

    return {
        "task_id": task_id,
        "attempt": attempt,
        "result": result,
        "checksum": checksum,
        "status": "SUCCESS"
    }


# =====================================================
# TASK MANAGER
# =====================================================

def main():

    start_time = time.perf_counter()

    print("=" * 65)
    print("       NEXUS FAULT TOLERANCE TEST")
    print("=" * 65)

    print(f"Total tasks : {TOTAL_TASKS}")
    print(f"Workers     : {MAX_WORKERS}")
    print(f"Max retries: {MAX_RETRIES}")

    pending_tasks = {
        task_id: 1
        for task_id in range(TOTAL_TASKS)
    }

    successful_results = {}
    failed_tasks = {}

    retry_count = 0

    # =================================================
    # PARALLEL EXECUTION AND RECOVERY
    # =================================================

    with ProcessPoolExecutor(
        max_workers=MAX_WORKERS
    ) as executor:

        while pending_tasks:

            futures = {}

            print("\n[MANAGER] Dispatching pending tasks...")

            for task_id, attempt in pending_tasks.items():

                future = executor.submit(
                    execute_task,
                    (task_id, attempt)
                )

                futures[future] = (task_id, attempt)

            next_pending = {}

            for future in as_completed(futures):

                task_id, attempt = futures[future]

                try:

                    result = future.result()

                    successful_results[task_id] = result

                    print(
                        f"[SUCCESS] Task {task_id} completed "
                        f"on attempt {attempt}"
                    )

                except Exception as error:

                    print(
                        f"[FAILURE] Task {task_id}: {error}",
                        file=sys.stderr,
                        flush=True
                    )

                    traceback.print_exc(file=sys.stderr)

                    if attempt <= MAX_RETRIES:

                        next_pending[task_id] = attempt + 1

                        retry_count += 1

                        print(
                            f"[RETRY] Task {task_id} scheduled "
                            f"for attempt {attempt + 1}"
                        )

                    else:

                        failed_tasks[task_id] = str(error)

                        print(
                            f"[PERMANENT FAILURE] Task {task_id} "
                            "exhausted retries."
                        )

            pending_tasks = next_pending

    # =================================================
    # VALIDATION
    # =================================================

    expected_successes = TOTAL_TASKS - 1

    assert len(successful_results) == expected_successes, (
        "Unexpected number of successful tasks"
    )

    assert 3 in successful_results, (
        "Recoverable task was not recovered"
    )

    assert 7 in failed_tasks, (
        "Permanent failure was not recorded"
    )

    # =================================================
    # REPORT GENERATION
    # =================================================

    elapsed = time.perf_counter() - start_time

    report = {

        "project": "NEXUS",

        "test": "Fault Tolerance and Recovery",

        "configuration": {
            "total_tasks": TOTAL_TASKS,
            "workers": MAX_WORKERS,
            "max_retries": MAX_RETRIES,
            "workload_size": WORKLOAD_SIZE
        },

        "summary": {
            "successful_tasks": len(successful_results),
            "permanently_failed_tasks": len(failed_tasks),
            "total_retries": retry_count,
            "execution_time_seconds": elapsed
        },

        "successful_results": successful_results,

        "failed_tasks": failed_tasks,

        "validation": {
            "recoverable_failure_recovered": 3 in successful_results,
            "permanent_failure_detected": 7 in failed_tasks,
            "successful_results_preserved": (
                len(successful_results) == expected_successes
            ),
            "overall_test_passed": True
        }
    }

    with open(OUTPUT_FILE, "w") as file:

        json.dump(report, file, indent=4)

    # =================================================
    # FINAL OUTPUT
    # =================================================

    print("\n" + "=" * 65)
    print("             FAULT TOLERANCE SUMMARY")
    print("=" * 65)

    print(f"Successful tasks  : {len(successful_results)}")
    print(f"Failed tasks      : {len(failed_tasks)}")
    print(f"Retry operations  : {retry_count}")
    print(f"Execution time    : {elapsed:.4f} seconds")

    print("\nTask 3 recovered  :", 3 in successful_results)
    print("Task 7 detected   :", 7 in failed_tasks)

    print("\nValidation results:")

    for name, value in report["validation"].items():

        print(f"{name}: {value}")

    print(f"\nReport saved: {OUTPUT_FILE}")

    print("\nNEXUS FAULT TOLERANCE TEST COMPLETED")


if __name__ == "__main__":
    main()
