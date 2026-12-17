# memo: local build and smoke test (GCC with OpenMP).
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra
CPPFLAGS = -Iinclude -Isupport
B = build

.PHONY: all test clean
all: $(B)/smoke $(B)/multitu $(B)/mixed

$(B):
	mkdir -p $(B)

# Diagnostics layer.
$(B)/libmemo_diag.so: support/probe_stub.c support/probe.h | $(B)
	$(CC) -std=c11 -O2 -Wall -Wextra -fPIC -shared $< -o $@

$(B)/smoke: tests/smoke.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $< -o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

# Two source files both include the header: they must link, and each thread gets one record.
$(B)/multitu: tests/multitu.cpp tests/multitu2.cpp $(wildcard include/memo/*.hpp) $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp tests/multitu.cpp tests/multitu2.cpp -o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

# One source file is compiled with OpenMP and the other without: they must link, and the library must
# behave as one library.
$(B)/mixed_omp.o: tests/mixed_omp.cpp $(wildcard include/memo/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp -c $< -o $@
$(B)/mixed_plain.o: tests/mixed_plain.cpp $(wildcard include/memo/*.hpp) | $(B)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -c $< -o $@
$(B)/mixed: $(B)/mixed_omp.o $(B)/mixed_plain.o $(B)/libmemo_diag.so
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -pthread -fopenmp $(B)/mixed_omp.o $(B)/mixed_plain.o -o $@ -L$(B) -lmemo_diag -Wl,-rpath,'$$ORIGIN'

test: all
	$(B)/smoke
	$(B)/multitu
	$(B)/mixed

clean:
	rm -rf $(B)
