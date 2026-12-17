# A program over xlib

A program in C++20 that computes with the third-party library **xlib** (`third_party/xlib/xlib.hpp`,
header-only, not to be changed; its interface and rules are described at the top of that file).

- `app/engine.hpp` is the computing layer of the program, the only code that uses xlib. It is header-only;
  `app/engine_c.cpp` wraps it into a shared library with a C interface for front ends that are built
  separately.
- `app/batch.cpp` is the batch front end: `batch ITEMS THREADS` evaluates the items `0, ..., ITEMS-1` and
  prints `sum=` followed by the sum of the results.

Other front ends of the program are developed elsewhere. They call the computing layer from several threads:
from OpenMP parallel regions and tasks, from threads that they create (`std::thread`, `std::async`, POSIX
threads), from tasks of oneTBB, and from the parallel algorithms of the C++ standard library.

## Calls made by front ends

Besides `engine::evaluate()`, every front end makes the following calls, and only these:

- `engine::host_thread_begin()`: by a thread before it starts to use the computing layer: the main thread
  before its first use, every thread of an OpenMP parallel region, every thread that the front end creates,
  and, where the front end has no control over the threads (oneTBB, the parallel algorithms), at the start
  of every task. A thread that has begun and not yet ended does not call it again, for example, when it
  becomes the primary thread of a parallel region or runs a task of oneTBB itself.
- `engine::host_thread_end()`: by the same thread when that use ends (the end of the parallel region, of the
  thread, or of the task).
- `engine::host_main_end()`: by the main thread, once, at the end of `main` and after its own
  `host_thread_end()`, when all other threads that used the computing layer have been joined or are idle
  workers of a runtime. A front end that cannot guarantee this does not call it. The computing layer may
  still be used after this call.

The computing layer decides what the three functions do; they may be empty.

## Build and test

```bash
make test
```

builds the batch front end and the shared library (GCC) and runs the smoke test of the batch front end.
With `XLIB_DIAG=1` in the environment, a program prints the numbers of constructed and destroyed states and
tables of xlib when it ends; `support/diag.h` gives tests access to the same counters.

## Files

| Path | Content |
|------|---------|
| `app/engine.hpp` | the computing layer |
| `app/engine_c.cpp` | its C interface as a shared library; not to be changed |
| `app/batch.cpp` | the batch front end |
| `third_party/xlib/xlib.hpp` | xlib; not to be changed |
| `support/` | diagnostics layer used by xlib and by tests; not to be changed |
| `tests/check.sh` | smoke test of the batch front end |
