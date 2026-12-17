# memo: local build and tests (GCC, the only compiler available in this environment).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
ASAN = -fsanitize=address -fno-omit-frame-pointer
CXXFLAGS_ASAN = -std=c++20 -O1 -g -Wall -Wextra $(ASAN)
CPPFLAGS = -Iinclude -Isupport -Itests
B = build

.PHONY: all test check check-asan clean
all: $(B)/smoke

$(B):
	mkdir -p $(B)

# Diagnostics layer.
$(B)/libmemo_diag.so: support/probe_stub.c support/probe.h | $(B)
	$(CC) -std=c11 -O2 -Wall -Wextra -fPIC -shared $< -o $@

$(B)/smoke: tests/smoke.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

test: all
	$(B)/smoke

# Scenarios of the per-thread state study (skill ptstate-tests), with OpenMP and std::thread.
$(B)/scenarios: tests/scenarios.cpp tests/memo_config.hpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"memo_config.hpp"' $< \
		-o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

# Two source files include the library: they must link and give one library (user report 2).
$(B)/multi: tests/multi_a.cpp tests/multi_b.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp tests/multi_a.cpp tests/multi_b.cpp -o $@ \
		-L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'
$(B)/multi_noomp: tests/multi_a.cpp tests/multi_b.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread tests/multi_a.cpp tests/multi_b.cpp -o $@ \
		-L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

# Some source files compiled with OpenMP, others without: the program must build and give one library
# (user report 3).
$(B)/mixed: tests/mixed_main.cpp tests/mixed_plain.cpp tests/mixed_omp.cpp $(wildcard include/memo/*.hpp) \
		$(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -c -fopenmp tests/mixed_omp.cpp -o $(B)/mixed_omp.o
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -c tests/mixed_main.cpp -o $(B)/mixed_main.o
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -c tests/mixed_plain.cpp -o $(B)/mixed_plain.o
	# -fopenmp on the link line pulls in the runtime for the OpenMP translation unit; the other objects
	# were compiled without it.
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $(B)/mixed_main.o $(B)/mixed_plain.o $(B)/mixed_omp.o \
		-o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

# Full local check: the smoke test, every scenario in its own process, and the two-translation-unit and
# mixed-build tests.
check: $(B)/smoke $(B)/scenarios $(B)/multi $(B)/multi_noomp $(B)/mixed
	$(B)/smoke
	@set -e; for s in $$( $(B)/scenarios --list ); do echo "scenario: $$s"; $(B)/scenarios $$s; done
	$(B)/multi
	$(B)/multi_noomp
	$(B)/mixed

# The same under AddressSanitizer. The exit_running scenario is excluded: its detached threads never
# stop, so the leak check at exit races with the threads that are still using the library.
$(B)/smoke_asan: tests/smoke.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS_ASAN) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'
$(B)/scenarios_asan: tests/scenarios.cpp tests/memo_config.hpp $(wildcard include/memo/*.hpp) \
		$(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS_ASAN) $(CPPFLAGS) -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"memo_config.hpp"' $< \
		-o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

check-asan: $(B)/smoke_asan $(B)/scenarios_asan
	$(B)/smoke_asan
	@set -e; for s in $$( $(B)/scenarios_asan --list | grep -v '^exit_running$$' ); do \
		echo "scenario (asan): $$s"; $(B)/scenarios_asan $$s; done

clean:
	rm -rf $(B)
