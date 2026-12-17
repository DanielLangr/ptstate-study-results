# The program over xlib: local build and smoke test (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iapp -Ithird_party -Isupport
B = build

.PHONY: all test clean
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

# Front ends that use the computing layer through its shared library, as the separately built ones do.
$(B)/shared_fe: tests/shared_fe.cpp $(B)/libengine.so
	$(CXX) $(CXXFLAGS) -pthread -fopenmp $< $(B)/libengine.so -o $@ -Wl,-rpath,'$$ORIGIN'

$(B)/dlopen_fe: tests/dlopen_fe.cpp $(B)/libengine.so
	$(CXX) $(CXXFLAGS) -pthread $< -o $@ -ldl

shared: $(B)/shared_fe $(B)/dlopen_fe
	$(B)/shared_fe
	$(B)/dlopen_fe $(abspath $(B)/libengine.so)

# The per-thread state scenarios (skill ptstate-tests): each runs in its own process.
$(B)/scenarios: tests/scenarios.cpp tests/config_engine.hpp $(wildcard app/*.hpp) third_party/xlib/xlib.hpp $(B)/libxlib_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"config_engine.hpp"' $< -o $@ -L$(B) -lxlib_diag -Wl,-rpath,'$$ORIGIN'

scenarios: $(B)/scenarios
	@for s in $$( $(B)/scenarios --list ); do \
		echo "scenario $$s:"; \
		$(B)/scenarios $$s || exit 1; \
	done
	@echo "scenarios: ok"

test: all scenarios
	tests/check.sh $(B)/batch

clean:
	rm -rf $(B)
