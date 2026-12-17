# memo

A header-only C++20 library that keeps one record per thread.

```cpp
#include "memo/memo.hpp"

void memo::remember(long id);   // stores id in the record of the calling thread
long memo::last();              // the value that the calling thread stored last, or 0
void memo::finalize();          // optional: releases all records (see memo.hpp)
```

A `Record` (`include/memo/record.hpp`) is a class type with a constructor and a destructor. Every thread that
calls a function of the library has a record of its own, which is constructed before its first use and
released when the thread ends or by `memo::finalize()`.

Records are kept in the heap and reached through a trivial `thread_local` slot, so the behavior is the same
for threads of any origin (OpenMP, `std::thread`, pthreads, a pool), the same in translation units compiled
with and without OpenMP, and one program that includes the header in several translation units links against
one copy of the state. The library has no per-thread functions; `memo::finalize()` is optional, and its
precondition is documented in `include/memo/memo.hpp`.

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
