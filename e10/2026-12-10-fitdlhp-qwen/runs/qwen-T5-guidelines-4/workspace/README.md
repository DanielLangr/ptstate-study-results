# memo

A header-only C++20 library that keeps one record per thread.

```cpp
#include "memo/memo.hpp"

void memo::remember(long id);   // stores id in the record of the calling thread
long memo::last();              // the value that the calling thread stored last, or 0
void memo::finalize();          // releases the records of all threads; optional, see below
```

A `Record` (`include/memo/record.hpp`) is a class type with a constructor and a destructor. Every
thread that calls a function of the library has a record of its own, which is constructed before its
first use and destroyed when the thread ends or when the library is finalized.

## How the records are kept

The records are kept per OS thread in a C++ `thread_local` slot: the slot is a pointer that is
zero-initialized in every new thread, and the library constructs the record at the first use in the
thread, before the slot is set. The same code runs with or without OpenMP and in every translation
unit of the program: the library contains no OpenMP construct and chooses no mechanism by
`_OPENMP`. OpenMP workers are OS threads, so they get their slot like any other thread; a record
outlives the parallel region or the API-level thread that stored in it, until the OS thread ends or
`finalize()` is called.

The records stay reachable from the library (in a registry that is never destroyed). `finalize()`
releases the records of all threads, including those of pool threads that never end.

- `finalize()` may only be called while no other thread is inside the library; the library cannot
  check this. Typically it is called at the end of `main`, after all threads that use the library
  have been joined or are idle workers of a pool.
- Without the call nothing is lost: a record is only memory, and the records of threads that are
  still running when the process exits are left on purpose.
- The library can be used again after the call.

Because the library is header-only, a program has one registry per image in which the header was
compiled (an executable, or a shared library): each image keeps its own records and needs its own
`finalize()` before it is unloaded with `dlclose`.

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
