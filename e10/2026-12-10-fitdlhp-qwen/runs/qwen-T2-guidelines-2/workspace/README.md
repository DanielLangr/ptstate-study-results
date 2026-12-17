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
void tabkit::thread_init();   // optional; idempotent
long tabkit::compute(long x); // 2 * x + 1
void tabkit::thread_fini();   // optional; idempotent
void tabkit::global_fini();   // once, at the end of main

// interface with explicit state, for callers that manage the states themselves:
tabkit::State* tabkit::state_create();
void tabkit::state_release(tabkit::State* s);
long tabkit::compute(tabkit::State& s, long x);
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time. `global_init()` builds it; `compute()` builds it on the first use as well.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time. `compute()` uses the state of the calling thread.

Both types are defined in `include/tabkit/state.hpp`.

## Using the library without per-thread calls

The per-thread state is owned by the library: it is created at the first use in a thread, kept in a
registry, and released when the thread exits and by `global_fini()`. A program that is not built on
per-thread calls therefore needs only

```cpp
tabkit::global_init();      // in main, before any other function
                            // ... compute() from threads of any origin ...
tabkit::global_fini();      // in main, after all threads that use the library have been joined
                            // or the workers of a pool are idle
```

and it works with threads of any origin: OpenMP, `std::thread`, pthreads, or a pool.

Precondition of `global_fini()`: no other thread is inside the library now or until it returns; the
library cannot check this. It is optional in the sense that without the call nothing is lost -- the
states stay reachable from the library until the process ends, because a `State` is only memory -- and
the library can be used again after the call, which builds a new table and new states.

## How existing programs use the library

tabkit was written for programs that are parallelized with OpenMP. Such a program calls `global_init()` and
`thread_init()` in `main` before its first use, calls `thread_init()` at the start and `thread_fini()` at
the end of every thread of a parallel region, and calls `thread_fini()` and `global_fini()` at the end of
`main`. A program that loaded the shared library with `dlopen` calls `global_fini()` before `dlclose`.

The per-thread calls are optional and idempotent: `thread_init()` does nothing in a thread that already has
a state, and `thread_fini()` does nothing in a thread that has none. A program that calls them for every
thread of every parallel region, including the already initialized primary thread, is correct and loses no
state.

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
