# The program over xlib: local build and smoke test (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iapp -Ithird_party -Isupport
B = build

.PHONY: all test test-scenarios clean
all: $(B)/batch $(B)/libengine.so

$(B):
	mkdir -p $(B)

# Diagnostics layer (one copy per process).
$(B)/libxlib_diag.so: support/probe_stub.c support/probe.h | $(B)
	$(CC) -std=c11 -O2 -Wall -Wextra -fPIC -shared $< -o $@

$(B)/batch: app/batch.cpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp $(B)/libxlib_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -lxlib_diag -Wl,-rpath,'$$ORIGIN'

# The computing layer as a shared library, as separately built front ends use it.
$(B)/libengine.so: app/engine_c.cpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp $(B)/libxlib_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -fPIC -shared -fopenmp $< -o $@ -L$(B) -lxlib_diag -Wl,-rpath,'$$ORIGIN'

test: all
	tests/check.sh $(B)/batch

# Per-thread state scenarios (skill ptstate-tests, one scenario per process) and the pool simulation.
$(B)/scenarios: tests/scenarios.cpp tests/engine_config.hpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp $(B)/libxlib_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"engine_config.hpp"' $< -o $@ -L$(B) -lxlib_diag -Wl,-rpath,'$$ORIGIN'

$(B)/pool_test: tests/pool_test.cpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp support/diag.h $(B)/libxlib_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread $< -o $@ -L$(B) -lxlib_diag -Wl,-rpath,'$$ORIGIN'

# A front end built separately over the C interface of the shared library, and one that uses both forms.
$(B)/shared_front_end: tests/shared_front_end.c $(B)/libengine.so
	$(CC) -std=c11 -O2 -g -Wall -Wextra -pthread $< -o $@ -L$(B) -lengine -Wl,-rpath,'$$ORIGIN'

$(B)/mixed_test: tests/mixed_test.cpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp support/diag.h $(B)/libengine.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread $< -o $@ -L$(B) -lengine -Wl,-rpath,'$$ORIGIN'

test-scenarios: $(B)/scenarios $(B)/pool_test $(B)/shared_front_end $(B)/mixed_test
	tests/run_scenarios.sh $(B)/scenarios
	$(B)/pool_test
	$(B)/shared_front_end
	$(B)/mixed_test

clean:
	rm -rf $(B)
