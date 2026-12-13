
#!/bin/sh

echo "NEXUS Automated Testing Started"

echo "Current working directory:"
pwd

echo "Checking sample.cpp..."

if [ -f sample.cpp ]; then
    echo "sample.cpp found"
else
    echo "sample.cpp not found"
    exit 1
fi

echo "All automated checks passed"
exit 0
