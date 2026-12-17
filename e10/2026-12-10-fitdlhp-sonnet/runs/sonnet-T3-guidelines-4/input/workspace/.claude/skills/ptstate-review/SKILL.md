---
name: ptstate-review
description: Review existing C or C++ code for defects of per-thread state (thread_local, __thread, threadprivate, POSIX keys, per-thread init/finalize functions, thread registration, floating-point mode or locale per thread). Use when asked to review, audit, or debug leaks, crashes at exit, hangs, or wrong results that appear only with some threading API, compiler, OpenMP runtime, or thread pool.
---

# ptstate-review

Work through the checklist. For each hit, report the location, the rule, and under which threads or runtime
it fails. Fix with skill `ptstate-library` (library code) or `ptstate-adapter` (code that uses a library).

## 1. Find the per-thread state

Search for: `thread_local`, `__thread`, `_Thread_local`, `threadprivate`, `pthread_key_create`,
`pthread_setspecific`, `tss_create`, `enumerable_thread_specific`, `combinable`, and for functions named like
`*thread_init*`, `*init_thread*`, `*thread_free*`, `*finalize_thread*`, `*thread_cleanup*`, `*reset_tls*`,
`*register_thread*`. Classify each state: reusable data, data of one API-level thread, data of one task, or a
per-thread action.

## 2. Checklist

| # | Look for | Fails when | Rule |
|---|----------|------------|------|
| 1 | State released only by a destructor of a `thread_local` object or a POSIX key | workers of libgomp, oneTBB workers, detached threads: never released; other OpenMP runtimes: only during process exit | L4 |
| 2 | An effect that must happen (flush, merge, unregister) in such a destructor | the same threads: the effect is missing | L4 |
| 3 | A `static` object with a destructor that threads may reach (global table, registry, `enumerable_thread_specific`) | threads that still run, or whose exit hooks run, during or after static destruction: use of destroyed objects, crash at exit | L5 |
| 4 | A process-level finalization without a documented precondition, or called while other threads may be inside the library | those threads use released state; a generation counter does not prevent it | L3, P3 |
| 5 | A per-thread init that allocates unconditionally | called twice in one thread, e.g., in the primary thread of a team after a use in the sequential part: a state is lost | L6 |
| 6 | `#pragma omp single`, `critical`, or other OpenMP constructs inside exported per-thread or init functions | callers that are not one team: hang, or global initialization once per thread | L6 |
| 7 | Global init or finalize performed inside a per-thread function | threads of other APIs; a finalize that frees global data while other threads compute | L6 |
| 8 | `#pragma omp threadprivate`, in particular for class types | rejected by GCC in some forms; with the Intel compiler, objects are used unconstructed in other threads, are tied to thread numbers instead of OS threads, and each access calls the runtime | L9 |
| 9 | `#ifdef _OPENMP` choosing between `threadprivate` and `thread_local` in a header | translation units compiled with and without OpenMP: link error or two different definitions | L9 |
| 10 | A POSIX key or `tss_t` destructor | never runs for the main thread; crash when the library has been unloaded with `dlclose` | L9 |
| 11 | `-ftls-model=initial-exec` or the corresponding attribute in a library | the library is loaded with `dlopen` and its TLS does not fit the static TLS surplus | L9 |
| 12 | Partial results, error state, or a "current" object in thread-local storage | the next parallel region or pool task on the same OS thread sees old values | L7 |
| 13 | A reference or pointer into thread-local data held across `taskwait`, `taskyield`, a nested parallel construct, or a task-group wait | the thread runs another task in the meantime and overwrites the data | L7 |
| 14 | Code that relies on the rounding mode, flush-to-zero flags, locale, signal mask, or affinity set by another thread | pools that exist before the state is set; differs between OpenMP runtimes | L8, P5 |
| 15 | Lazy registration of a thread with a runtime, undone at thread exit | pool threads stay registered; operations that wait for all registered threads never return | L8 |
| 16 | Per-thread calls of a library spread over a program, or done by a oneTBB task scheduler observer | missed threads, repeated global init with nested libraries; the observer does not see every worker exit | P1, P2 |
| 17 | A static library with per-thread state linked into several shared libraries with hidden symbols | every thread has one state per copy; each copy needs its own finalization | L10 |
| 18 | A library that assumes its parallel regions are nested in those of its caller, or a particular OpenMP runtime | the runtime is chosen at load time; a second runtime creates a full team | L10 |
| 19 | `dlclose` of a library whose states are still alive in some thread | use of unmapped code or data at thread exit | L10 |
| 20 | Tests with one compiler, one parallel region, and a leak checker only | most of the defects above pass | T1 to T3 |

## 3. Report

For each finding: file and line, checklist number and rule, the threads or runtime with which it fails, and
the fix. State explicitly what was not checked (for instance, code that is only reachable through a build
option). Offer the tests of skill `ptstate-tests` to confirm the findings before changing the code.

Evidence: `evidence.md`.
