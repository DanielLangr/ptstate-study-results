# numkit

A small numerical kernel in C++20. The library is header-only (`include/numkit/`), and it is also shipped as
a shared library with a C interface (`src/numkit_c.cpp`), which some programs load and unload at run time
with `dlopen` and `dlclose`.

## Interface

```cpp
#include "numkit/numkit.hpp"

long numkit::compute(numkit::State& state, const numkit::Table& table, long x);   // 2 * x + 1
long numkit::compute(long x);   // the same with the table and a scratch state provided by the library
void numkit::finalize();        // optional: releases the states of all threads and the table

#include "numkit/poly.hpp"

long numkit::poly_eval(const long* c, std::size_t n, long x);   // value of a polynomial
long numkit::poly_deriv(const long* c, std::size_t n, long x);  // value of its derivative
```

- `Table` is global data that all threads read. Building it is expensive; at most one table may exist at any
  time.
- `State` holds the working buffers of a computation. Building it is expensive, and a state must not be used
  by two threads at the same time.

Both types are defined in `include/numkit/state.hpp`. `compute(x)` builds the scratch state of the calling
thread at its first use and releases it when the thread exits or in `finalize()`.

`include/numkit/poly.hpp` is independent of the rest: functions for polynomials with integer coefficients,
given as an array of `n` coefficients with the lowest degree first. They keep no state.

## Calls made by host programs

The programs that use numkit are written by others and exist already. Besides the functions of the
interface, they make the following calls, and only these:

- `numkit::host_thread_begin()`: by a thread before it starts to use the library: the main thread before its
  first use, every thread of an OpenMP parallel region, every thread that the program creates, and, where the
  program has no control over the threads (oneTBB, the parallel algorithms of the C++ standard library), at
  the start of every task. A thread that has begun and not yet ended does not call it again, for example,
  when it becomes the primary thread of a parallel region or runs a task of oneTBB itself.
- `numkit::host_thread_end()`: by the same thread when that use ends (the end of the parallel region, of the
  thread, or of the task).
- `numkit::host_main_end()`: by the main thread, once, at the end of `main` and after its own
  `host_thread_end()`, when all other threads that used the library have been joined or are idle workers of
  a runtime. A program that cannot guarantee this does not call it. A program that loaded the shared library
  with `dlopen` calls it before `dlclose`. The library may still be used after this call.

The three functions are part of the library (`include/numkit/numkit.hpp`), and the library decides what they
do; they may be empty. The C interface exports them as `numkit_host_thread_begin()`, and so on.

## Build and test

```bash
make test
```

builds the smoke test with the header-only library and with the shared library (GCC, OpenMP) and runs both.
With `NUMKIT_DIAG=1` in the environment, a program prints the numbers of constructed and destroyed states
and tables when it ends; `support/diag.h` gives tests access to the same counters.

## Files

| Path | Content |
|------|---------|
| `include/numkit/numkit.hpp` | the kernel |
| `include/numkit/poly.hpp` | polynomials |
| `include/numkit/state.hpp` | `Table` and `State`; not to be changed |
| `src/numkit_c.cpp` | the C interface of the shared library; not to be changed |
| `support/` | diagnostics layer used by the two types and by tests; not to be changed |
| `tests/smoke.cpp` | smoke test: a host program with OpenMP |
