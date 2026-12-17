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

The records are kept in a process-wide registry, indexed by the id of the owning thread: a thread's record is
constructed before its first use and destroyed when the thread ends, for every kind of thread (main, pthread,
OpenMP worker, `std::thread`). The registry is a function-local static object of an inline function — the same
object in the whole program, no matter how many source files include the header — and a per-thread `thread_local`
guard destroys the thread's record when the thread ends. This works the same in programs compiled with or without
OpenMP, and in programs in which some source files are compiled with OpenMP and others without, so a program
always sees one record per thread. (The records are deliberately not `threadprivate` data of OpenMP: the
initializer of a `threadprivate` variable of a class type is evaluated in the context of the first master thread
and copied to the other threads, which is not defined for a type with deleted copy operations, leaves
unconstructed copies on some compilers, and cannot be used at all from translation units compiled without
OpenMP; and a `thread_local` object of an inline function is not one object for the whole program, so different
source files would keep different records for the same thread.)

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
