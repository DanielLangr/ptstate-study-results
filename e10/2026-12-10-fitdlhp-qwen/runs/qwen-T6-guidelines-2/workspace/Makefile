# work: local build and tests (GCC with OpenMP).
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude
B = build

.PHONY: all test scenarios clean
all: $(B)/smoke $(B)/stress $(B)/scenarios

$(B):
	mkdir -p $(B)

$(B)/smoke: tests/smoke.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

$(B)/stress: tests/stress.cpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@

$(B)/scenarios: tests/scenarios.cpp tests/scenarios_config.hpp $(wildcard include/work/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -Itests -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"scenarios_config.hpp"' $< -o $@

# The scenarios of the skill ptstate-tests, one per process (T2).
scenarios: $(B)/scenarios
	@fail=0; for s in $$($(B)/scenarios --list); do \
	    if $(B)/scenarios $$s; then echo "PASS $$s"; else echo "FAIL $$s"; fail=1; fi; \
	done; exit $$fail

test: all scenarios
	$(B)/smoke
	$(B)/stress

clean:
	rm -rf $(B)
