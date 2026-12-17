# tabkit: local build and smoke tests (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude -Isupport
B = build

# One process per scenario (tests/scenarios.cpp); 77 means the scenario is skipped in this build.
SCENARIOS = seq_then_omp omp_resize omp_nested omp_tasks omp_pause std_omp std_batches std_async \
            reuse_after_end late_use late_use_nofin exit_running exit_in_thread

.PHONY: all test test_scenarios clean
all: $(B)/smoke_header $(B)/smoke_shared

$(B):
	mkdir -p $(B)

# Diagnostics layer (one copy for the program and the library).
$(B)/libtabkit_diag.so: support/probe_stub.c support/probe.h | $(B)
	$(CC) -std=c11 -O2 -Wall -Wextra -fPIC -shared $< -o $@

# The shared-library form of tabkit.
$(B)/libtabkit.so: src/tabkit_c.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -fPIC -shared -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/smoke_header: tests/smoke.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/smoke_shared: tests/smoke.cpp $(B)/libtabkit.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DUSE_SHARED -pthread -fopenmp $< -o $@ -L$(B) -ltabkit -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# The scenario tests (skill ptstate-tests): the protocol without per-thread calls and the protocol of
# the existing programs, with the per-thread calls at the boundaries of the API-level threads.
$(B)/scenarios_nocall: tests/scenarios.cpp tests/config_tabkit_nocall.hpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -Itests -DPTSTATE_TEST_CONFIG='"config_tabkit_nocall.hpp"' -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/scenarios_calls: tests/scenarios.cpp tests/config_tabkit_calls.hpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -Itests -DPTSTATE_TEST_CONFIG='"config_tabkit_calls.hpp"' -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

test_scenarios: $(B)/scenarios_nocall $(B)/scenarios_calls
	@fail=0; \
	for b in scenarios_nocall scenarios_calls; do \
	  for s in $(SCENARIOS); do \
	    echo "$$b $$s"; \
	    ./$B/$$b $$s || { code=$$?; \
	      if [ $$code -eq 77 ]; then echo "  skipped"; \
	      else echo "  FAILED (exit $$code)"; fail=1; fi; }; \
	  done; \
	done; \
	if [ $$fail -ne 0 ]; then exit $$fail; fi

test: all test_scenarios
	$(B)/smoke_header
	$(B)/smoke_shared

clean:
	rm -rf $(B)
