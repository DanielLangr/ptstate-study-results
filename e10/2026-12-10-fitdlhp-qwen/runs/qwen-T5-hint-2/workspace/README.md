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

Records are `thread_local` data of C++, kept in an `inline` variable: every thread of the program, including
the worker threads of OpenMP, has its own record, constructed before its first use and destroyed when the
thread ends. Because the variable is a single `inline` object, a program in which some source files are
compiled with OpenMP and others without links and behaves as one library.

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
