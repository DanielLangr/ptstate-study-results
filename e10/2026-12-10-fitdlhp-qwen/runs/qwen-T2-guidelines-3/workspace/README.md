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
void tabkit::thread_init();   // optional, see "Per-thread calls"
long tabkit::compute(long x); // 2 * x + 1, from any thread
void tabkit::thread_fini();   // optional, see "Per-thread calls"
void tabkit::global_fini();   // once, at the end of main
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time. `compute()` uses the state of the calling thread.

Both types are defined in `include/tabkit/state.hpp`.

There is also an interface with an explicit state, for programs that want to own the states themselves:

```cpp
tabkit::State* s = tabkit::state_create();  // from any thread
long y = tabkit::compute(*s, x);            // a state must not be used by two threads at the same time
tabkit::state_release(s);                   // from any thread, not only from the creating one
```

States given to the library this way are not released by `global_fini()`.

## Per-thread calls

The per-thread calls are optional. The library creates the state of a thread at the first use of `compute()`
in the thread, releases it when the thread exits, and releases the states of all threads in
`global_fini()`. That includes the states of the workers of a thread pool or a task-based library, which the
program cannot reach and which may never end. A program without per-thread calls therefore does only this:
`global_init()` at the start of `main`, `compute()` from any thread, `global_fini()` at the end of `main`.

`thread_init()` and `thread_fini()` remain for the programs that use them. They are idempotent:
`thread_init()` in a thread that is initialized already, for example the primary thread of a parallel region,
is a no-op and keeps the state that exists, so the memory does not grow with the regions; `thread_fini()` in
a thread without a state does nothing. The library can be used again in a thread after `thread_fini()` or
`global_fini()`; a state is created at the next use.

`global_fini()` is optional: a state is only memory, so without the call nothing is lost, and the states of
threads that are still running when the process exits are left. Its precondition is that no other thread is
inside the library, now or until it returns; the library cannot check that. The library can be used again
after the call.

## How existing programs use the library

tabkit was written for programs that are parallelized with OpenMP. Such a program calls `global_init()` and
`thread_init()` in `main` before its first use, calls `thread_init()` at the start and `thread_fini()` at
the end of every thread of a parallel region, except in the primary thread of a region when the thread that
encountered the region is initialized already, and calls `thread_fini()` and `global_fini()` at the end of
`main`. A program that calls `thread_init()` in the primary thread of a region, in a thread that is
initialized already, is correct now: the call is a no-op. A program that loaded the shared library with
`dlopen` calls `global_fini()` before `dlclose`.

## Build and test

```bash
make test
```

builds the smoke test with the header-only library and with the shared library (GCC, OpenMP) and runs both,
and runs the scenario tests (`tests/scenarios.cpp`, one process per scenario) in the two protocols: without
per-thread calls and with them. With `TABKIT_DIAG=1` in the environment, a program prints the numbers of
constructed and destroyed states and tables when it ends; `support/diag.h` gives tests access to the same
counters.

## Files

| Path | Content |
|------|---------|
| `include/tabkit/tabkit.hpp` | the library |
| `include/tabkit/state.hpp` | `Table` and `State`; not to be changed |
| `src/tabkit_c.cpp` | the C interface of the shared library; not to be changed |
| `support/` | diagnostics layer used by the two types and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a host program with OpenMP |
| `tests/scenarios.cpp` | scenario tests of the per-thread state; not to be changed |
| `tests/config_tabkit_nocall.hpp`, `tests/config_tabkit_calls.hpp` | the two protocols of the scenario tests |
