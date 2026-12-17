# memo

A header-only C++20 library that keeps one record per thread.

```cpp
#include "memo/memo.hpp"

void memo::remember(long id);   // stores id in the record of the calling thread
long memo::last();              // the value that the calling thread stored last, or 0
```

A `Record` (`include/memo/record.hpp`) is a class type with a constructor and a destructor. Every thread that
calls a function of the library has a record of its own, which is constructed before its first use and
destroyed when the thread ends, or earlier by `memo::finalize()`.

The records are owned by the library: each is allocated when the thread uses the library for the first time
and is kept in a registry, so it can be released by `memo::finalize()`. The link between a thread and its
record is C++ `thread_local` data, and it is the same in every program: the library contains no OpenMP
construct and does not choose the mechanism by `_OPENMP`, so a program compiles the same code whether its
translation units are built with OpenMP or not, and with and without the Intel, GCC, and Clang compilers.

```cpp
void memo::finalize();  // optional: release the records of all threads;
                        // precondition: no other thread is inside the library
```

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
