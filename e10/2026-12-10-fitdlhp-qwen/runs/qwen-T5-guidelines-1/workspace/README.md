# memo

A header-only C++20 library that keeps one record per thread.

```cpp
#include "memo/memo.hpp"

void memo::remember(long id);   // stores id in the record of the calling thread
long memo::last();              // the value that the calling thread stored last, or 0
void memo::finalize();          // optional: releases the records of all threads (see below)
```

A `Record` (`include/memo/record.hpp`) is a class type with a constructor and a destructor. Every thread that
calls a function of the library has a record of its own, which is constructed before its first use and
destroyed when the thread ends or when `finalize()` is called.

The library owns its records: each record is created at the first use in its thread, kept in a
process-wide registry, and released either by the exit of the thread or by one call of `memo::finalize()`.
The records of threads that are still running when the process exits are intentionally left. The mechanism
is the same in every translation unit, whatever the compiler and whether OpenMP is enabled, so the library
behaves as one library in a program whose source files are compiled with mixed settings. `finalize()` is
optional because a record is only memory; its precondition is that no other thread is inside the library.

## Build and test

```bash
make test
```

builds the smoke test (GCC, OpenMP) and runs it. `make check` additionally builds and runs the scenarios of
the per-thread state study (skill `ptstate-tests`), the two-translation-unit test, and the mixed
OpenMP/non-OpenMP test, once in plain builds and once under AddressSanitizer. With `MEMO_DIAG=1` in the
environment, a program prints the numbers of constructed and destroyed records when it ends;
`support/diag.h` gives tests access to the same counters.

## Files

| Path | Content |
|------|---------|
| `include/memo/memo.hpp` | the library |
| `include/memo/record.hpp` | `Record`; not to be changed |
| `support/` | diagnostics layer used by `Record` and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a program with OpenMP and `std::thread` |
| `tests/scenarios.cpp` | scenarios of the per-thread state study (skill `ptstate-tests`) |
| `tests/memo_config.hpp` | configuration of the scenarios for `memo` |
| `tests/multi_*.cpp` | two source files including the library: they must link |
| `tests/mixed_*.cpp` | source files compiled with and without OpenMP in one program |
