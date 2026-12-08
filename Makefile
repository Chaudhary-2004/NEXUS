CXX = g++
CXXFLAGS = -Wall -Wextra -Wpedantic -std=c++20 -pthread
INCLUDE = -Iinclude

SRC = $(shell find src -name '*.cpp')

OBJ = $(SRC:src/%.cpp=build/%.o)

TARGET = build/nexus

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CXX) $(CXXFLAGS) $(OBJ) -o $(TARGET)

build/%.o: src/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf build

.PHONY: all run clean