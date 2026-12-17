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

Records are `thread_local` data of C++: one `inline` variable in the library header is a single entity shared
by all translation units of the program and gives every thread of the process -- the main thread, OpenMP
worker threads, `std::thread`, threads created any other way -- an instance of its own, regardless of which
translation units are compiled with OpenMP. OpenMP worker threads are ordinary operating-system threads, so
ordinary C++ thread storage covers them. (The OpenMP `threadprivate` attribute is not used: it is initialized
differently by different compilers, so a record could not rely on its constructor having run, and a
per-translation-unit choice between the two mechanisms would give different definitions of the same variable
in different translation units of a mixed build.)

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
