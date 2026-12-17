# tabkit: local build and smoke tests (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude -Isupport
B = build

.PHONY: all test clean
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

test: all
	$(B)/smoke_header
	$(B)/smoke_shared

# Extended tests: the scenarios of the library under test, without and with per-thread calls, the
# program without per-thread calls, the regression test for the per-region leak, and the use without
# any initialization call.
SCEN = tests/scenarios.cpp
$(B)/scenarios_none: $(SCEN) tests/tabkit_config.hpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"tabkit_config.hpp"' $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/scenarios_pert: $(SCEN) tests/tabkit_config_pert.hpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"tabkit_config_pert.hpp"' $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/nothread: tests/nothread.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/regress_grow: tests/regress_grow.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/lazy: tests/lazy.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/dlopen: tests/dlopen.c $(B)/libtabkit.so
	$(CC) $(CFLAGS) $(CPPFLAGS) -pthread -ldl $< -o $@

test-extra: $(B)/scenarios_none $(B)/scenarios_pert $(B)/nothread $(B)/regress_grow $(B)/lazy $(B)/dlopen
	@for s in $(B)/scenarios_none $(B)/scenarios_pert; do \
	  for sc in $$($$s --list); do \
	    echo "== $$s $$sc"; $$s $$sc || exit 1; \
	  done; \
	done
	$(B)/nothread
	$(B)/regress_grow
	$(B)/lazy
	$(B)/dlopen $(B)/libtabkit.so

# The same builds with AddressSanitizer: it reports a use of released state directly. The leak check is
# off, because states left in threads that still run at process end are intentional.
ASAN = -fsanitize=address -fno-omit-frame-pointer

$(B)/asan_scenarios_none: $(SCEN) tests/tabkit_config.hpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(ASAN) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"tabkit_config.hpp"' $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/asan_nothread: tests/nothread.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(ASAN) $(CPPFLAGS) -pthread $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/asan_regress_grow: tests/regress_grow.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(ASAN) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

asan: $(B)/asan_scenarios_none $(B)/asan_nothread $(B)/asan_regress_grow
	@for s in $(B)/asan_scenarios_none; do \
	  for sc in $$($$s --list); do \
	    echo "== asan $$sc"; ASAN_OPTIONS=detect_leaks=0 $$s $$sc || exit 1; \
	  done; \
	done
	ASAN_OPTIONS=detect_leaks=0 $(B)/asan_nothread
	ASAN_OPTIONS=detect_leaks=0 $(B)/asan_regress_grow

clean:
	rm -rf $(B)
