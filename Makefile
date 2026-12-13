
CXX = g++
CXXFLAGS = -Wall -Wextra -Wpedantic -std=c++20 -pthread
INCLUDE = -Iinclude

# Common implementation files
SRC = $(filter-out src/main.cpp src/api_main.cpp,$(shell find src -name '*.cpp'))

OBJ = $(SRC:src/%.cpp=build/%.o)

TARGET = build/nexus
API_TARGET = build/nexus_api

# Build both executables
all: $(TARGET) $(API_TARGET)

# NEXUS main executable
$(TARGET): $(OBJ) build/main.o
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $^ -o $@

# NEXUS API executable
$(API_TARGET): $(OBJ) build/api_main.o
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $^ -o $@

# Compile common source files
build/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

# Compile main entry point
build/main.o: src/main.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

# Compile API entry point
build/api_main.o: src/api_main.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

# Run NEXUS engine
run: $(TARGET)
	@echo ""
	@echo "=================================="
	@echo "       NEXUS ENGINE STARTED"
	@echo "=================================="
	./$(TARGET)

# Run API server
api: $(API_TARGET)
	@echo ""
	@echo "=================================="
	@echo "       NEXUS API SERVER"
	@echo "=================================="
	@echo "Address: http://127.0.0.1:8080"
	@echo "=================================="
	./$(API_TARGET)

# Clean build files
clean:
	rm -rf build

.PHONY: all run api clean
