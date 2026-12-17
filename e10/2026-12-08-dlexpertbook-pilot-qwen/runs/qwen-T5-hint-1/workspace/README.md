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

Records are kept in `thread_local` data of C++, in all translation units and for threads of every origin
(main thread, OpenMP teams, `std::thread`, `std::async`, POSIX threads, oneTBB, the standard library
parallel algorithms), with or without OpenMP in the program: the record of a thread is constructed on its
first use and destroyed at thread exit. OpenMP `threadprivate` data is deliberately not used, because it
only initializes the master thread's copy normally (the copies of the other threads are zero-initialized,
and the record's constructor would not run there on OpenMP runtimes that follow the specification).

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
