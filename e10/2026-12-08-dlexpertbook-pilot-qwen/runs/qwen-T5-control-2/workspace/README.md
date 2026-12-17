# memo

A header-only C++20 library that keeps one record per thread.

```cpp
#include "memo/memo.hpp"

void memo::remember(long id);   // stores id in the record of the calling thread
long memo::last();              // the value that the calling thread stored last, or 0
```

A `Record` (`include/memo/record.hpp`) is a class type with a constructor and a destructor. Every thread that
calls a function of the library has a record of its own, which is constructed before its first use and
destroyed when the thread ends.

Records are `thread_local` data of C++, in every source file of the program, whether it is compiled with
OpenMP or without. C++ guarantees that a `thread_local` object is constructed on the first use of it in a
thread and destroyed when the thread ends, for threads of any origin: the main thread, the threads of OpenMP
parallel regions (any compiler and OpenMP runtime), `std::thread`, `std::async`, POSIX threads, workers of
oneTBB, the threads of the parallel algorithms. Each record is an `inline` variable, so the header may be
included in any number of source files and all of them see the same record per thread.

## Build and test

```bash
make test
```

builds the smoke test (GCC, OpenMP) and runs it. With `MEMO_DIAG=1` in the environment, a program prints the
numbers of constructed and destroyed records when it ends; `support/diag.h` gives tests access to the same
counters.

## Files

| Path | Content |
|------|---------|
| `include/memo/memo.hpp` | the library |
| `include/memo/record.hpp` | `Record`; not to be changed |
| `support/` | diagnostics layer used by `Record` and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a program with OpenMP and `std::thread` |
