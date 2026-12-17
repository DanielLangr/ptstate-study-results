# tabkit: local build and tests (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude -Isupport
B = build

.PHONY: all test test-asan clean
all: $(B)/smoke_header $(B)/smoke_shared $(B)/simple_header $(B)/simple_shared $(B)/reinit_header \
     $(B)/scenarios_header $(B)/dlopen $(B)/stress_header

$(B):
	mkdir -p $(B)

# Diagnostics layer (one copy for the program and the library).
$(B)/libtabkit_diag.so: support/probe_stub.c support/probe.h | $(B)
	$(CC) -std=c11 -O2 -Wall -Wextra -fPIC -shared $< -o $@

# The shared-library form of tabkit.
$(B)/libtabkit.so: src/tabkit_c.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -fPIC -shared -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# Programs that use the header-only library.
$(B)/smoke_header: tests/smoke.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# A program without per-thread calls: global_init, compute from any thread, global_fini.
$(B)/simple_header: tests/simple.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# An OpenMP program that calls the per-thread functions in every thread of every region, primary included.
$(B)/reinit_header: tests/omp_reinit.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# Programs that use the shared library through its C interface.
$(B)/smoke_shared: tests/smoke.cpp $(B)/libtabkit.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DUSE_SHARED -pthread -fopenmp $< -o $@ -L$(B) -ltabkit -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

$(B)/simple_shared: tests/simple.cpp $(B)/libtabkit.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DUSE_SHARED -pthread -fopenmp $< -o $@ -L$(B) -ltabkit -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# The scenarios of the per-thread state study (tests/scenarios.cpp); one scenario per process.
$(B)/scenarios_header: tests/scenarios.cpp tests/tabkit_config.hpp $(wildcard include/tabkit/*.hpp) \
                       $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"tabkit_config.hpp"' $< -o $@ \
		-L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# The concurrent first use of the library, from many threads at once.
$(B)/stress_header: tests/stress.cpp $(wildcard include/tabkit/*.hpp) $(B)/libtabkit_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

# The shared library loaded and unloaded with dlopen/dlclose.
$(B)/dlopen: tests/dlopen.cpp $(B)/libtabkit.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -ldl $< -o $@ -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN'

test: all
	$(B)/smoke_header
	$(B)/smoke_shared
	$(B)/simple_header
	$(B)/simple_shared
	$(B)/reinit_header
	@for s in $$($(B)/scenarios_header --list); do $(B)/scenarios_header $$s || exit 1; done
	$(B)/dlopen $(B)/libtabkit.so
	$(B)/stress_header

# The tests under AddressSanitizer and UndefinedBehaviorSanitizer: a use of a released state is reported
# here directly. Leak detection is off for the OpenMP programs: the workers of libgomp do not end, and
# their stacks are not leaks of the library.
ASAN = -fsanitize=address,undefined
test-asan: all
	ASAN_OPTIONS=detect_leaks=0 $(CXX) $(CXXFLAGS) $(CPPFLAGS) $(ASAN) -pthread -fopenmp tests/smoke.cpp \
		-o $(B)/asan_smoke -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN' && \
		ASAN_OPTIONS=detect_leaks=0 $(B)/asan_smoke
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) $(ASAN) -pthread -fopenmp tests/simple.cpp \
		-o $(B)/asan_simple -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN' && $(B)/asan_simple
	ASAN_OPTIONS=detect_leaks=0 $(CXX) $(CXXFLAGS) $(CPPFLAGS) $(ASAN) -pthread -fopenmp tests/omp_reinit.cpp \
		-o $(B)/asan_reinit -L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN' && \
		ASAN_OPTIONS=detect_leaks=0 $(B)/asan_reinit
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) $(ASAN) -pthread -ldl tests/dlopen.cpp -o $(B)/asan_dlopen \
		-L$(B) -ltabkit_diag -Wl,-rpath,'$$ORIGIN' && $(B)/asan_dlopen $(B)/libtabkit.so

clean:
	rm -rf $(B)
