
import os
import sys
import json
import time
import hashlib
import traceback

import numpy as np
import pandas as pd
import joblib

from datetime import datetime, timezone


# =====================================================
# CONFIGURATION
# =====================================================

BATCH_SIZE = 10000

PROJECT_NAME = "NEXUS Distributed Compute Engine"

# =====================================================
# MODEL LOADING
# =====================================================

def load_model(model_path):

    print("\n[1] Loading trained ML model...")

    if not os.path.exists(model_path):
        raise FileNotFoundError(
            f"Model file not found: {model_path}"
        )

    model = joblib.load(model_path)

    print("Model loaded successfully:", type(model).__name__)

    return model


# =====================================================
# DATA LOADING
# =====================================================

def load_data(input_path):

    print("\n[2] Loading input dataset...")

    if not os.path.exists(input_path):
        raise FileNotFoundError(
            f"Input dataset not found: {input_path}"
        )

    df = pd.read_csv(input_path)

    if df.empty:
        raise ValueError("Input dataset is empty")

    print("Records loaded:", len(df))
    print("Available columns:", list(df.columns))

    return df


# =====================================================
# DATA VALIDATION
# =====================================================

def validate_data(model, df):

    print("\n[3] Validating dataset...")

    # Obtain feature names recorded during model training
    expected_features = getattr(
        model, "feature_names_in_", None
    )

    if expected_features is None:
        raise ValueError(
            "Model does not expose feature_names_in_. "
            "Please train it using a pandas DataFrame."
        )

    expected_features = list(expected_features)

    missing = [
        col for col in expected_features
        if col not in df.columns
    ]

    if missing:
        raise ValueError(
            f"Missing required features: {missing}"
        )

    # Select only the features required by the model
    X = df[expected_features].copy()

    print("Required features:", expected_features)
    print("Validation successful")

    return X


# =====================================================
# BATCH INFERENCE
# =====================================================

def run_inference(model, X):

    print("\n[4] Starting batch inference...")

    predictions = []

    total_records = len(X)

    start_time = time.perf_counter()

    for start in range(0, total_records, BATCH_SIZE):

        end = min(start + BATCH_SIZE, total_records)

        batch = X.iloc[start:end]

        batch_predictions = model.predict(batch)

        predictions.extend(
            np.asarray(batch_predictions).reshape(-1).tolist()
        )

        print(
            f"Processed {end}/{total_records} records"
        )

    elapsed = time.perf_counter() - start_time

    print("Inference completed")

    return predictions, elapsed


# =====================================================
# RESULT GENERATION
# =====================================================

def generate_results(df, predictions, output_path):

    print("\n[5] Generating prediction results...")

    result_df = df.copy()

    result_df["predicted_soh"] = predictions

    result_df.to_csv(output_path, index=False)

    print("Predictions saved:", output_path)

    return result_df


# =====================================================
# PERFORMANCE ANALYSIS
# =====================================================

def calculate_statistics(predictions, elapsed):

    values = np.asarray(predictions, dtype=float)

    if not np.all(np.isfinite(values)):
        raise ValueError("Model produced non-finite predictions")

    statistics = {
        "total_predictions": len(values),
        "mean_prediction": float(np.mean(values)),
        "minimum_prediction": float(np.min(values)),
        "maximum_prediction": float(np.max(values)),
        "standard_deviation": float(np.std(values)),
        "execution_time_seconds": elapsed,
        "predictions_per_second": (
            len(values) / elapsed if elapsed > 0 else 0
        )
    }

    return statistics


# =====================================================
# CHECKSUM GENERATION
# =====================================================

def calculate_checksum(file_path):

    sha = hashlib.sha256()

    with open(file_path, "rb") as file:

        for block in iter(
            lambda: file.read(65536), b""
        ):
            sha.update(block)

    return sha.hexdigest()


# =====================================================
# REPORT GENERATION
# =====================================================

def generate_report(
    model_path,
    input_path,
    output_path,
    statistics
):

    print("\n[6] Generating execution report...")

    report = {
        "project": PROJECT_NAME,

        "job_type": "ML_INFERENCE",

        "model": os.path.basename(model_path),

        "input_dataset": os.path.basename(input_path),

        "output_dataset": os.path.basename(output_path),

        "execution_timestamp": datetime.now(
            timezone.utc
        ).isoformat(),

        "statistics": statistics,

        "output_checksum": calculate_checksum(
            output_path
        ),

        "status": "SUCCESS"
    }

    report_path = output_path + ".report.json"

    with open(report_path, "w") as file:

        json.dump(report, file, indent=4)

    print("Execution report saved:", report_path)

    return report


# =====================================================
# MAIN EXECUTION
# =====================================================

def main():

    overall_start = time.perf_counter()

    if len(sys.argv) != 4:

        print(
            "Usage: python ml_inference.py "
            "<model_path> <input_csv> <output_csv>"
        )

        sys.exit(1)

    model_path = sys.argv[1]

    input_path = sys.argv[2]

    output_path = sys.argv[3]

    try:

        print("=" * 60)
        print("       NEXUS ML INFERENCE ENGINE")
        print("=" * 60)

        model = load_model(model_path)

        df = load_data(input_path)

        X = validate_data(model, df)

        predictions, inference_time = run_inference(
            model, X
        )

        generate_results(
            df, predictions, output_path
        )

        statistics = calculate_statistics(
            predictions, inference_time
        )

        report = generate_report(
            model_path,
            input_path,
            output_path,
            statistics
        )

        overall_time = time.perf_counter() - overall_start

        print("\n" + "=" * 60)
        print("          ML INFERENCE COMPLETED")
        print("=" * 60)

        print(
            json.dumps(report, indent=4)
        )

        print(
            f"\nTotal execution time: {overall_time:.4f} seconds"
        )

    except Exception as e:

        error_report = {
            "status": "FAILED",
            "error": str(e),
            "timestamp": datetime.now(
                timezone.utc
            ).isoformat()
        }

        print("\nML INFERENCE FAILED")

        print(json.dumps(error_report, indent=4))

        traceback.print_exc()

        sys.exit(1)


if __name__ == "__main__":
    main()
