
CXX = g++
CXXFLAGS = -Wall -Wextra -Wpedantic -std=c++20 -pthread -MMD -MP
INCLUDE = -Iinclude

# MySQL Connector/C++ library
MYSQL_LIBS = -lmysqlcppconn

# Common implementation files
SRC = $(filter-out src/main.cpp src/api_main.cpp src/database_test.cpp,$(shell find src -name '*.cpp'))

OBJ = $(SRC:src/%.cpp=build/%.o)

# Generated dependency files
DEP = $(OBJ:.o=.d) build/main.d build/api_main.d

TARGET = build/nexus
API_TARGET = build/nexus_api

# Build both executables
all: $(TARGET) $(API_TARGET)

# NEXUS main executable
$(TARGET): $(OBJ) build/main.o
	$(CXX) $(CXXFLAGS) $^ -o $@ $(MYSQL_LIBS)

# NEXUS API executable
$(API_TARGET): $(OBJ) build/api_main.o
	$(CXX) $(CXXFLAGS) $^ -o $@ $(MYSQL_LIBS)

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
api: run-api

run-api: $(API_TARGET)
	@if [ -z "$$NEXUS_DB_PASSWORD" ]; then \
		echo "Error: NEXUS_DB_PASSWORD is not set."; \
		exit 1; \
	fi
	./$(API_TARGET)

# Clean build files
clean:
	rm -rf build

# Include compiler-generated dependencies
-include $(DEP)

.PHONY: all run api run-api clean
