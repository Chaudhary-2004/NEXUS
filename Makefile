
CXX = g++
CXXFLAGS = -Wall -Wextra -Wpedantic -std=c++20 -pthread
INCLUDE = -Iinclude

# Common NEXUS implementation files (exclude the test entry point)
SRC = $(filter-out src/main.cpp,$(shell find src -name '*.cpp'))

OBJ = $(SRC:src/%.cpp=build/%.o)

TARGET = build/nexus
API_TARGET = build/nexus_api

all: $(TARGET)

# Existing test executable
$(TARGET): $(OBJ) build/main.o
	$(CXX) $(CXXFLAGS) $(OBJ) build/main.o -o $(TARGET)

# New web API executable
$(API_TARGET): $(OBJ) build/api_main.o
	$(CXX) $(CXXFLAGS) $(OBJ) build/api_main.o -o $(API_TARGET)

# Compile common implementation files
build/%.o: src/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

# Existing test entry point
build/main.o: src/main.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

# New API entry point
build/api_main.o: api_main.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

api: $(API_TARGET)
	./$(API_TARGET)

clean:
	rm -rf build

.PHONY: all run api clean
