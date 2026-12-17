---
name: ptstate-tests
description: Add tests that reveal defects of per-thread state in a C++ library or program (leaked or lost states, use of missing or released state, repeated global initialization, crashes at thread or process exit). Use after implementing or changing per-thread state, or when asked to test thread-safety of a library that keeps state per thread.
---

# ptstate-tests

Defects of per-thread state are silent and depend on the configuration: a test with one OpenMP region and
one compiler passes with almost every design. These tests use the library the way it fails.

## Steps

1. Copy [scenarios.cpp](scenarios.cpp) into the tests of the project.
2. Write a configuration header from [config_example.hpp](config_example.hpp): one call that uses the
   per-thread state and checks its result, the calls that the library requires at the boundaries of threads
   and at the end of `main` (empty functions if none), and a count of the states that exist.
3. **Count the states (T3).** If the library has no counter, add one to the state type (an atomic counter
   incremented in its constructor and decremented in its destructor, or around its allocation and release).
   Do not rely on a leak checker alone: a state left in a thread that is still running at process exit is
   still reachable and is not reported as lost.
4. Build `scenarios.cpp` with the library and register one test per scenario (`./scenarios --list` prints the
   names; each scenario needs its own process; exit status 0 passes, 77 means skipped).
5. **Run with more than one OpenMP runtime (T1)**: at least GCC (libgomp) and Clang or the Intel compiler
   (libomp, libiomp5). They differ in when worker threads end, in whether tasks are switched at `taskyield`,
   and in what workers inherit; each hides defects that the other shows.
6. Run the scenarios once more under a memory checker (Valgrind, or AddressSanitizer), which reports a use of
   released state directly.
7. If the library is also built as a shared library or loaded with `dlopen`, run the scenarios in that form
   too; unload only after the finalization.

## The scenarios

| Scenario | What it covers |
|----------|----------------|
| `seq_then_omp` | use in the sequential part, then a parallel region: the primary thread is already initialized |
| `omp_resize` | regions with 4, 2, and 4 threads: surplus threads end or idle, new ones appear |
| `omp_nested`, `omp_tasks` | nested teams; tasks with scheduling points |
| `omp_pause` | the workers are ended between two regions |
| `std_omp` | threads of another API that run parallel regions |
| `std_batches`, `std_async` | threads that end before `main` does; later threads may reuse their storage |
| `tbb_pool`, `par_algorithm` | workers of a pool that the program cannot reach and that do not end (`-DPTSTATE_TEST_TBB`) |
| `reuse_after_end` | the library is used again after its finalization |
| `late_use`, `late_use_nofin` | use from a static destructor after `main`, with and without the clean-up |
| `exit_running` | threads still use the library while the process exits, without clean-up |
| `exit_in_thread` | a thread other than the main one calls `exit` |

The first ten end in `main` with no thread inside the library: they must give correct results and leave no
state. The last four are exit scenarios: they must not crash or compute wrong results, but states may be
left (see L3 and P3). Disable `reuse_after_end` and the `late_use` scenarios in the configuration if the
library does not promise them.

The states are counted at the end of `main`, after the clean-up of the program. A design that releases
states only by thread-exit hooks therefore fails wherever a thread that used the library is still alive at
that point, including the main thread. This is intended: nothing guarantees that those hooks run (L4).

## Reading a failure

- A crash in `omp_pause` only with Clang, in a library that has `critical` constructs: the runtime of Clang
  fails in a critical section that ran before a hard pause and runs again after it (LLVM issue 154201). This
  is not a defect of the library; leave the scenario out of the runs with Clang.
- "state(s) not released" in `omp_*` only with GCC: the state is released by a thread-exit hook, and the
  workers of libgomp never end (L4).
- Not released in `tbb_pool`: the same for pool workers, or per-thread finalize calls tied to threads
  instead of tasks (P1).
- A hang in `seq_then_omp`: a per-thread function contains an OpenMP worksharing construct (L6).
- A crash at exit in `exit_running` or under the memory checker: something is destroyed during static
  destruction (L5).
- Wrong result or missing state in `late_use`: the state is reached through a `thread_local` object with a
  destructor (L2).

Evidence: `evidence.md`, rules T1 to T3.
