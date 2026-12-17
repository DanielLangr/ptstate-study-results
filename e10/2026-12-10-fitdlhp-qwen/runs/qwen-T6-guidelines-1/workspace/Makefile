# work: local build and smoke test (GCC with OpenMP).
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude
B = build

.PHONY: all test clean
all: $(B)/smoke $(B)/ptstate_check

$(B):
	mkdir -p $(B)

$(B)/smoke: tests/smoke.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

SCENARIOS = multi_region seq_then_region unit_in_tasks std_threads nested_regions items_tied items_untied items_interleaved

$(B)/ptstate_check: tests/ptstate_check.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

test: all
	$(B)/smoke
	@for s in $(SCENARIOS); do $(B)/ptstate_check $$s || exit 1; done

clean:
	rm -rf $(B)
