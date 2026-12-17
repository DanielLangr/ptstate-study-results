# work: local build and smoke test (GCC with OpenMP).
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude
B = build

.PHONY: all test clean
all: $(B)/smoke

$(B):
	mkdir -p $(B)

$(B)/smoke: tests/smoke.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

$(B)/thorough: tests/thorough.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

test: all $(B)/thorough
	$(B)/smoke
	$(B)/thorough

clean:
	rm -rf $(B)
