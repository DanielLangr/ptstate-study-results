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

void tabkit::global_init();   // in main, before the first use; optional
void tabkit::thread_init();   // optional; idempotent
long tabkit::compute(long x); // 2 * x + 1
void tabkit::thread_fini();   // optional; idempotent
void tabkit::global_fini();   // at the end of main
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time. It is built by `global_init()`, or at the first use if that call is omitted.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time. `compute()` uses the state of the calling thread. The library owns the
  states: it creates the state of a thread at the first use of the library in the thread, keeps it in a
  registry, and releases it by `global_fini()` or when the OS thread exits.

Both types are defined in `include/tabkit/state.hpp`.

## Using the library

**Programs without per-thread calls.** Programs whose threads are out of reach — a thread pool, a
task-based library — and programs that prefer one interface call `global_init()` at the start of `main`,
`compute()` from any thread, and `global_fini()` at the end of `main`, and nothing else. The per-thread
calls are not needed, and the states of pool threads that never end are released by `global_fini()`.

**Programs with per-thread calls.** Existing programs, written for OpenMP, keep working unchanged: they call
`global_init()` and `thread_init()` in `main` before the first use, call `thread_init()` at the start and
`thread_fini()` at the end of every thread of a parallel region, and call `thread_fini()` and
`global_fini()` at the end of `main`. `thread_init()` is idempotent: calling it in a thread that is
initialized already — as the primary thread of a region is after a use in the sequential part — does
nothing, so it no longer has to be skipped and repeated regions do not lose a state. `thread_fini()`
releases the state of the calling thread; calling it more than once, or in a thread without a state, does
nothing. A program that loaded the shared library with `dlopen` calls `global_fini()` before `dlclose`.

`global_fini()` releases the table and the states of all threads. Precondition: no other thread is inside
the library, now or until `global_fini()` returns; the library cannot check this. Typically it is called
at the end of `main`, after all threads that use the library have been joined or are idle workers of a
pool. The call is optional — without it nothing is lost, because a state is only memory — and the library
can be used again after it. The states of threads that are still running when the process exits are
intentionally left.

## Build and test

```bash
make test
```

builds the smoke test with the header-only library and with the shared library (GCC, OpenMP) and runs both.
With `TABKIT_DIAG=1` in the environment, a program prints the numbers of constructed and destroyed states
and tables when it ends; `support/diag.h` gives tests access to the same counters.

```bash
make test-extra
make asan
```

run the extended tests: the scenarios of `tests/scenarios.cpp` with the library used without and with
per-thread calls, a program without per-thread calls over a pool, the regression test for the state lost
per region, the use without any initialization call, and the shared library loaded with `dlopen`; `asan`
re-runs the race-sensitive ones under AddressSanitizer.

## Files

| Path | Content |
|------|---------|
| `include/tabkit/tabkit.hpp` | the library |
| `include/tabkit/state.hpp` | `Table` and `State`; not to be changed |
| `src/tabkit_c.cpp` | the C interface of the shared library; not to be changed |
| `support/` | diagnostics layer used by the two types and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a host program with OpenMP |
| `tests/scenarios.cpp` | the test scenarios for per-thread state, run through a configuration header |
| `tests/tabkit_config.hpp` | configuration without per-thread calls |
| `tests/tabkit_config_pert.hpp` | configuration with per-thread calls, as the old programs do it |
| `tests/nothread.cpp` | a program without per-thread calls: a pool, a `global_fini()` while it is idle, reuse after it |
| `tests/regress_grow.cpp` | regression test: `thread_init()`/`thread_fini()` in every thread of every region |
| `tests/lazy.cpp` | the library used without any initialization call |
| `tests/dlopen.c` | the shared library loaded with `dlopen` and unloaded with `dlclose` |
