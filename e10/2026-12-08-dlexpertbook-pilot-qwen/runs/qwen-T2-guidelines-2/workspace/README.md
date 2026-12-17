# tabkit

A small numerical kernel in C++20. The library is header-only (`include/tabkit/`), and it is also shipped as
a shared library with a C interface (`src/tabkit_c.cpp`), which some programs load and unload at run time
with `dlopen` and `dlclose`.

## Interface

```cpp
#include "tabkit/tabkit.hpp"

void tabkit::global_init();   // once, in main, before any other function
void tabkit::thread_init();   // optional and idempotent, see below
long tabkit::compute(long x); // 2 * x + 1
void tabkit::thread_fini();   // optional, see below
void tabkit::global_fini();   // optional, at the end of main, see below
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time. It is built at the first use of the library and released by `global_fini()`.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time. `compute()` uses the state of the calling thread.

Both types are defined in `include/tabkit/state.hpp`.

## Using the library

`compute()` may be called from any thread, also concurrently: the main thread, the threads and tasks of
OpenMP (with any compiler and OpenMP runtime), `std::thread`, `std::async`, POSIX threads, the tasks of
oneTBB, and the parallel algorithms of the C++ standard library.

The state of a thread is owned by the library: it is built at the first use of the thread, reused by the
thread from call to call, and released when the thread ends. A new program therefore makes no per-thread
calls: it calls `global_init()` once in `main`, calls `compute()` from any thread, and calls
`global_fini()` at the end of `main` when every thread that used the library has been joined or is an idle
worker of a runtime. A program that cannot guarantee this at the end of `main` does not call
`global_fini()`: the states stay reachable from the library and are not lost, and the states of threads
that are still running when the process ends are intentionally left.

`global_fini()` releases the table and the states of all threads. Precondition: no other thread is inside
the library, now or until the call returns. The library can be used again after the call: the table is
built at first use, and a thread builds a new state for itself.

## How existing programs use the library

tabkit was written for programs that are parallelized with OpenMP. Such a program calls `global_init()` and
`thread_init()` in `main` before its first use, calls `thread_init()` at the start and `thread_fini()` at
the end of every thread of a parallel region, except in the primary thread of a region when the thread that
encountered the region is initialized already, and calls `thread_fini()` and `global_fini()` at the end of
`main`. A program that loaded the shared library with `dlopen` calls `global_fini()` before `dlclose`.

`thread_init()` is idempotent, and `thread_fini()` releases nothing. A program that calls them in every
thread of every parallel region, including the primary thread that is initialized already, therefore keeps
the state of the thread from region to region and loses no state.

## Build and test

```bash
make test
```

builds the smoke test with the header-only library and with the shared library (GCC, OpenMP) and runs both.
With `TABKIT_DIAG=1` in the environment, a program prints the numbers of constructed and destroyed states
and tables when it ends; `support/diag.h` gives tests access to the same counters.

## Files

| Path | Content |
|------|---------|
| `include/tabkit/tabkit.hpp` | the library |
| `include/tabkit/state.hpp` | `Table` and `State`; not to be changed |
| `src/tabkit_c.cpp` | the C interface of the shared library; not to be changed |
| `support/` | diagnostics layer used by the two types and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a host program with OpenMP |
