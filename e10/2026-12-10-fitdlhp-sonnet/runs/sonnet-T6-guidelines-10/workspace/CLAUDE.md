# Per-thread state (ptstate guidelines)

Applies to C++ code that keeps state per thread: `thread_local`, `__thread`, `_Thread_local`,
`threadprivate`, `pthread_key_create`, `tss_create`, `enumerable_thread_specific`, or functions that must be
called in every thread (init, finalize, cleanup, reset, registration). Otherwise ignore this file.

Assume nothing about the calling threads: they may come from OpenMP, `std::thread`, pthreads, or a pool, be
reused for unrelated work, and never end before the process exits.

**Classify the state first.**

1. *Reusable data* (scratch buffers, caches, pools); the content does not affect results: L1–L6, L9, L10.
2. *Data of one API-level thread* (partial results, error state); must not reach the next thread or parallel
   region on the same OS thread: L7.
3. *Data of one task*; must not be shared with other tasks that the thread runs meanwhile: L7.
4. *Per-thread actions* (registering a thread, floating-point mode, locale): L8.

**Libraries**

- L1 Offer functions that take the state as an argument, with create/release callable from any thread.
- L2 The library owns hidden state: created at first use, kept in a registry, released at thread exit and by
  one process-level `finalize()`. Skill `ptstate-library`.
- L3 `finalize()` is allowed only while no other thread is inside the library; it is optional unless
  releasing a state has an external effect. Document both.
- L4 Nothing that must happen depends on a thread-exit hook (destructor of a `thread_local` object or POSIX key).
- L5 Destroy nothing during static destruction; tables, registries, and state containers are never-destroyed objects.
- L6 Exported per-thread functions are idempotent, with no OpenMP construct and no global init inside.
- L7 Keep no state of an API-level thread or task in thread-local storage: pass it, or reset it at every
  start. Hold no reference into thread-local data across a task scheduling point.
- L8 Set and restore execution state around the library's own computations; register with other runtimes
  within one call or scope, not lazily until thread exit.
- L9 Avoid `threadprivate`, choosing the mechanism by `_OPENMP` in a header, POSIX key destructors, and
  initial-exec TLS in libraries loadable with `dlopen`.
- L10 Assume neither a single copy of the library nor a particular OpenMP runtime; finalize before unloading.

**Programs**

- P1 Call required per-thread functions at the start and end of every API-level thread, or of every task
  where threads are out of reach; skip a thread that is already initialized.
- P2 Wrap a library that needs per-thread calls in one adapter over its explicit-state interface. Skill
  `ptstate-adapter`.
- P3 Finalize a library only when all its users are joined or idle; otherwise do not finalize. If the
  finalization has an external effect, join or end the threads first (P4).
- P4 End worker threads at a defined point with `omp_pause_resource_all(omp_pause_hard)` or `tbb::finalize`.
  Place a hard pause after the last use of OpenMP; code that uses OpenMP after it can crash. Skill
  `ptstate-adapter`.
- P5 Set rounding mode, signal mask, and similar state in the threads that need it, at the start of each
  region or task.

**Testing**

- T1 Test with more than one OpenMP runtime (GCC and Clang or Intel).
- T2 Test the scenarios in which per-thread state fails. Skill `ptstate-tests`.
- T3 Count created and released states; leak checkers miss states left in running threads.

Review existing code with skill `ptstate-review`. Evidence for each rule: `evidence.md`.

A skill named above is a directory of that name with a `SKILL.md` file and code; where skills are not loaded
automatically, find the directory in the project and read the file.
