
import sys

print("NEXUS ML Training Started")

# Read arguments passed by NEXUS
dataset_path = sys.argv[1]
model_output_path = sys.argv[2]
parameters = sys.argv[3:]

print("Dataset:", dataset_path)
print("Model output:", model_output_path)

print("Training parameters:")

for a in parameters:
    print(a)

print("NEXUS ML Training Completed")
