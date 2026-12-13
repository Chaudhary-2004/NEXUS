
CXX = g++
CXXFLAGS = -Wall -Wextra -Wpedantic -std=c++20 -pthread
INCLUDE = -Iinclude

SRC = $(shell find src -name '*.cpp')

OBJ = $(SRC:src/%.cpp=build/%.o)

TARGET = build/nexus
API_TARGET = build/nexus_api

all: $(TARGET)

$(TARGET): $(OBJ) build/main.o
	$(CXX) $(CXXFLAGS) $(OBJ) build/main.o -o $(TARGET)

$(API_TARGET): $(OBJ) build/api_main.o
	$(CXX) $(CXXFLAGS) $(OBJ) build/api_main.o -o $(API_TARGET)

build/%.o: src/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

build/main.o: main.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c main.cpp -o build/main.o

build/api_main.o: api_main.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c api_main.cpp -o build/api_main.o

run: $(TARGET)
	./$(TARGET)

api: $(API_TARGET)
	./$(API_TARGET)

clean:
	rm -rf build

.PHONY: all run api clean
