
import math
import random
import time
import json
import os
import hashlib
from concurrent.futures import ProcessPoolExecutor, as_completed


# ---------------- CONFIGURATION ----------------

TOTAL_POINTS = 12_000_000
CHUNK_SIZE = 1_000_000
WORKERS = min(os.cpu_count() or 2, 8)

OUTPUT_FILE = "nexus_computation_report.json"


# ---------------- MONTE CARLO WORKER ----------------

def calculate_chunk(args):
    chunk_id, points, seed = args

    random.seed(seed)

    inside = 0
    distance_sum = 0.0

    for _ in range(points):

        x = random.random()
        y = random.random()

        distance = x * x + y * y

        if distance <= 1.0:
            inside += 1

        distance_sum += distance

    return {
        "chunk_id": chunk_id,
        "points": points,
        "inside": inside,
        "distance_sum": distance_sum
    }


# ---------------- NUMERICAL INTEGRATION ----------------

def simpson_integration(n):

    if n % 2 != 0:
        n += 1

    a = 0.0
    b = math.pi

    h = (b - a) / n

    result = math.sin(a) + math.sin(b)

    for i in range(1, n):

        x = a + i * h

        if i % 2 == 0:
            result += 2 * math.sin(x)
        else:
            result += 4 * math.sin(x)

    return result * h / 3


# ---------------- MAIN COMPUTATION ----------------

def main():

    start_time = time.perf_counter()

    print("=" * 60)
    print("       NEXUS ADVANCED COMPUTATION WORKLOAD")
    print("=" * 60)

    print(f"Total points : {TOTAL_POINTS:,}")
    print(f"Chunk size   : {CHUNK_SIZE:,}")
    print(f"Workers      : {WORKERS}")

    chunks = []

    remaining = TOTAL_POINTS
    chunk_id = 0

    while remaining > 0:

        current = min(CHUNK_SIZE, remaining)

        chunks.append(
            (chunk_id, current, 1000 + chunk_id)
        )

        remaining -= current
        chunk_id += 1

    print("\nStarting parallel computation...\n")

    total_inside = 0
    total_distance = 0.0
    completed_chunks = 0

    with ProcessPoolExecutor(max_workers=WORKERS) as executor:

        futures = [
            executor.submit(calculate_chunk, chunk)
            for chunk in chunks
        ]

        for future in as_completed(futures):

            result = future.result()

            total_inside += result["inside"]
            total_distance += result["distance_sum"]

            completed_chunks += 1

            print(
                f"Completed chunk "
                f"{result['chunk_id']}: "
                f"{result['points']:,} points"
            )

    # ---------------- RESULTS ----------------

    pi_estimate = 4.0 * total_inside / TOTAL_POINTS

    absolute_error = abs(math.pi - pi_estimate)

    relative_error = absolute_error / math.pi

    average_distance = total_distance / TOTAL_POINTS

    # ---------------- NUMERICAL INTEGRATION ----------------

    print("\nRunning Simpson numerical integration...")

    integration_result = simpson_integration(2_000_000)

    integration_error = abs(2.0 - integration_result)

    # ---------------- REPORT GENERATION ----------------

    elapsed = time.perf_counter() - start_time

    report = {
        "project": "NEXUS Distributed Compute Engine",
        "workload": "Parallel Monte Carlo Simulation",

        "configuration": {
            "total_points": TOTAL_POINTS,
            "chunk_size": CHUNK_SIZE,
            "workers": WORKERS,
            "completed_chunks": completed_chunks
        },

        "monte_carlo": {
            "estimated_pi": pi_estimate,
            "actual_pi": math.pi,
            "absolute_error": absolute_error,
            "relative_error": relative_error,
            "average_squared_distance": average_distance
        },

        "numerical_integration": {
            "method": "Simpson's Rule",
            "estimated_integral": integration_result,
            "actual_integral": 2.0,
            "absolute_error": integration_error
        },

        "performance": {
            "execution_time_seconds": elapsed,
            "points_per_second": TOTAL_POINTS / elapsed
        }
    }

    serialized = json.dumps(report, indent=4)

    with open(OUTPUT_FILE, "w") as file:
        file.write(serialized)

    checksum = hashlib.sha256(
        serialized.encode()
    ).hexdigest()

    print("\n" + "=" * 60)
    print("             COMPUTATION COMPLETED")
    print("=" * 60)

    print(f"Estimated Pi       : {pi_estimate}")
    print(f"Actual Pi          : {math.pi}")
    print(f"Absolute Error     : {absolute_error}")
    print(f"Integration Result : {integration_result}")
    print(f"Integration Error  : {integration_error}")
    print(f"Execution Time     : {elapsed:.4f} seconds")
    print(f"Throughput         : {TOTAL_POINTS / elapsed:,.0f} points/sec")
    print(f"Chunks Completed   : {completed_chunks}")
    print(f"SHA256             : {checksum}")

    print(f"\nReport saved to: {OUTPUT_FILE}")


if __name__ == "__main__":
    main()
