---
name: ptstate-library
description: Implement or refactor per-thread state inside a C++ library (scratch buffers, caches, pools, thread_local data, per-thread init/finalize functions) so that it works with threads of any origin. Use when writing or changing library code that keeps state per thread.
---

# ptstate-library

Goal: a library whose functions can be called from any thread (OpenMP, `std::thread`, pthreads, a thread
pool) with no per-thread calls by the program, and whose state can be released by one call.

## Steps

1. **Classify the state** (see the instruction file). This skill is for *reusable data*. State of one
   API-level thread or of one task does not belong in thread-local storage at all (L7): make it an argument.
2. **Provide the explicit-state interface (L1)**: functions that take the state as an argument, plus
   `state_create()` and `state_release()` that may be called from any thread. Implement everything else on
   top of it. It is also the fastest interface: use it in the inner loops of the library itself.
3. **Add the hidden-state functions (L2)** only if callers need functions without a state argument. Copy
   the management part of [mylib.cpp](mylib.cpp) (interface in [mylib.hpp](mylib.hpp)) and replace `State`
   and `Table`. Keep every element; each has a reason given in a "why" comment.
4. **Document `finalize()` (L3)** with the text in `mylib.hpp`: optional, precondition "no other thread is
   inside the library", the library is usable afterwards, states of threads still running at process exit
   are left on purpose. This holds where the states are only memory. If releasing a state has an external
   effect (a buffer is written out, a counter is merged, something is unregistered), `finalize()` is
   required: say so, and add a function by which a thread makes the effect of its own state take place,
   for threads that are still running when the library is finalized or the process ends.
5. **Keep the old per-thread functions working (L6)** if the library exported them: make them idempotent
   no-ops or thin wrappers (`thread_init()` may call `own_state()`; `thread_finalize()` may do nothing), with
   no OpenMP construct and no global initialization inside.
6. **Test** with skill `ptstate-tests`.

## Rules that the implementation must keep

- The registry and anything else with a destructor that threads may reach is allocated with `new` and never
  deleted, or released only in `finalize()` (L5). No `static` object with a destructor, no
  `enumerable_thread_specific` with static storage.
- The per-thread slot is a `thread_local` variable of a trivial type with constant initialization (L9). The
  object with a destructor (`Owner`) only releases memory early; it holds no pointer that the library needs.
- An effect that must happen (flushing a buffer, merging a counter, unregistering) goes into `finalize()` and
  into an explicit per-thread function, never only into a destructor that runs at thread exit (L3, L4). It
  takes place only for the states that are released: the reference code loses it for every thread that is
  still running when the process exits.
- The global table is created at first use under a lock, not in an exported per-thread function and not in an
  OpenMP `single` construct (L6).
- A compiled library keeps the management in one source file. In a header-only library, mark the variables
  and functions `inline`; note that a static library linked into several shared libraries with hidden
  symbols then has one registry per copy, and each copy needs its own `finalize()` (L10).
- Before a library is unloaded with `dlclose`, its `finalize()` must have been called (L10).

## Cost

One access through `own_state()` reads one atomic counter and one thread-local variable. Measured: 2.4 to
2.7 ns in an executable, 3.8 to 6.9 ns in a shared library (x86-64), against 1.1 to 1.4 ns for a pointer
argument. This does not matter for a function that does substantial work per call. For a function of a few
nanoseconds, call the explicit-state functions and obtain the state once outside the loop.

## Do not

- Do not use `#pragma omp threadprivate`, POSIX key destructors, or `#ifdef _OPENMP` to choose the mechanism
  (L9).
- Do not release states in `finalize()` "only if no thread is running": the library cannot know. State the
  precondition instead (L3).
- Do not add a lock to `compute()` to make `finalize()` safe; it does not cover a thread that is between
  obtaining the state and using it, and it costs every call.

Evidence: `evidence.md`, rules L1 to L5, L9, L10.
