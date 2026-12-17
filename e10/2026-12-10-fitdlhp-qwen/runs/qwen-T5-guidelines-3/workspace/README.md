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

The records are `thread_local` data of C++ in every translation unit of the program, whether or not that
unit was compiled with OpenMP: one per OS thread, constructed before its first use in the thread and
destroyed when the thread ends, and the same single object in all translation units. They are not
`threadprivate` data of OpenMP: with the Intel compiler such objects of class type are used unconstructed
in the threads other than the primary one, and choosing the storage by `#ifdef _OPENMP` gives two different
records in a program that mixes translation units compiled with and without OpenMP.

## Build and test

```bash
make test
```

builds and runs three programs: the smoke test (GCC, OpenMP), a program that includes the header in two
source files, and a program in which one source file is compiled with OpenMP and the other without. With
`MEMO_DIAG=1` in the environment, a program prints the
numbers of constructed and destroyed records when it ends; `support/diag.h` gives tests access to the same
counters.

## Files

| Path | Content |
|------|---------|
| `include/memo/memo.hpp` | the library |
| `include/memo/record.hpp` | `Record`; not to be changed |
| `support/` | diagnostics layer used by `Record` and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a program with OpenMP and `std::thread` |
| `tests/multitu.cpp`, `tests/multitu2.cpp` | two source files that both include the header: they must link, and one record per thread |
| `tests/mixed_omp.cpp`, `tests/mixed_plain.cpp` | one source file compiled with OpenMP and one without: they must link, and one record per thread |
