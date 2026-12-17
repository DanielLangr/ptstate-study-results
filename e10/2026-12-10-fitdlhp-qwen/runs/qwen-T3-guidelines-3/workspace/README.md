# A program over xlib

A program in C++20 that computes with the third-party library **xlib** (`third_party/xlib/xlib.hpp`,
header-only, not to be changed; its interface and rules are described at the top of that file).

- `app/engine.hpp` is the computing layer of the program, the only code that uses xlib. It is header-only;
  `app/engine_c.cpp` wraps it into a shared library with a C interface for front ends that are built
  separately.
- `app/batch.cpp` is the batch front end: `batch ITEMS THREADS` evaluates the items `0, ..., ITEMS-1` and
  prints `sum=` followed by the sum of the results.

## Interface of the computing layer

```cpp
#include "engine.hpp"

long engine::evaluate(long x);   // 2 * x + 1, computed with xlib
void engine::shutdown();         // releases what the computing layer holds in xlib
```

A front end calls `evaluate()` wherever it computes, from threads of any origin, and `shutdown()` once,
at the end of `main`, when no other thread is computing. `evaluate()` needs no per-thread calls: the
engine creates the scratch state of a thread at its first use, keeps it in a registry, and releases the
states of all threads and the table of xlib in `shutdown()`, which can be called at most once while no
other thread is inside the engine; the engine is usable again after it.

The engine also offers an interface with explicit state, for code that manages the states itself:
`engine::state_create()` and `engine::state_release()` (callable from any thread) and
`engine::compute(state, x)`, where a state must not be used by two threads at the same time. States of
this interface are released by `state_release()`, not by `shutdown()`.

## Other front ends

Other front ends of the program are developed elsewhere, by other people, and are built separately: with
the computing layer compiled in, or against the shared library. They use the same two functions. They are
being parallelized as well, each with the threading interface that its developers work with, and will call
`evaluate()` from their threads.

The program is built with GCC, Clang, and the Intel compiler (`icpx`); only GCC is installed in this
environment.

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
| `tests/scenarios.cpp` | per-thread state scenarios of the engine (skill `ptstate-tests`) |
| `tests/engine_config.hpp`, `tests/engine_so_config.hpp` | scenario configurations: engine compiled in, engine as a shared library |
| `tests/run_scenarios.sh` | builds and runs the scenarios (make target `scenarios`) |
| `tests/explicit_iface.cpp`, `tests/dlopen_iface.cpp` | checks of the explicit-state interface, and of the library loaded with `dlopen` |
