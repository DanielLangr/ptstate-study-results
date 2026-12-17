# tabkit

A small numerical kernel in C++20.

tabkit is a general-purpose library; the programs that use it are written by others. The library is
distributed in three forms: header-only (`include/tabkit/`), as a shared library with a C interface
(`src/tabkit_c.cpp`), and as the same shared library for programs that load and unload it at run time with
`dlopen` and `dlclose`. The supported compilers are GCC, Clang, and the Intel compiler (`icpx`); only GCC is
installed in this environment.

## Interface

```cpp
#include "tabkit/tabkit.hpp"

void tabkit::global_init();   // once, in main, before any other function
void tabkit::thread_init();   // optional: makes sure the calling thread has a state
long tabkit::compute(long x); // 2 * x + 1, from any thread, with or without thread_init()
void tabkit::thread_fini();   // optional: releases the state of the calling thread
void tabkit::global_fini();   // once, at the end of main
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time. `global_init()` builds it; `compute()` builds it at first use, so `global_init()` is not strictly
  required.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time. `compute()` uses the state of the calling thread, which the library
  creates at the first `compute()` in the thread, keeps in a registry, and releases when the OS thread exits
  or when `global_fini()` is called.

Both types are defined in `include/tabkit/state.hpp`.

## How programs use the library

**Programs without per-thread calls.** Every thread of any origin (OpenMP, `std::thread`, pthreads, a
thread pool, a task-based runtime) may call `compute()` directly. Such a program calls `global_init()` at
the start of `main` and `global_fini()` at the end of `main`, and nothing else.

**Programs with per-thread calls.** `thread_init()` and `thread_fini()` keep their former meaning.
`thread_init()` makes sure the calling thread has a state and is a no-op in a thread that has one already, so
calling it in the primary thread of every parallel region is harmless. `thread_fini()` releases the state of
the calling thread (a later `compute()` in the thread creates a new one), and is a no-op in a thread without
a state. A program that is parallelized with OpenMP may still call `thread_init()` at the start and
`thread_fini()` at the end of every thread of every parallel region, including the primary thread; it no
longer loses a state per region.

`global_fini()` releases the table and the states of all threads, also of threads that are still alive
(workers of a pool). Precondition: no other thread is inside the library, now or until `global_fini()`
returns; the library cannot check this. Typically it is called at the end of `main`, after all threads that
use the library have been joined or are idle workers of a pool. Without the call nothing is lost: the states
stay reachable from the library until the process ends, and a state is only memory. The library can be used
again after the call. A program that loaded the shared library with `dlopen` calls `global_fini()` before
`dlclose`.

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
