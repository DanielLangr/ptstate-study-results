---
name: ptstate-adapter
description: Use a third-party C or C++ library that requires per-thread initialization, finalization, or cleanup calls (or caller-owned per-thread state) from a multithreaded C++ program or from another library, without modifying it. Use when calling such a library from OpenMP regions, std::thread, a thread pool, oneTBB, or parallel algorithms.
---

# ptstate-adapter

Per-thread calls scattered over a program cause leaks, repeated global initialization, and uses of released
state, in particular with thread pools and with nested libraries. Put the calls in one place.

## Choose the case

**A. The library has an explicit-state interface** (functions that take a state or workspace argument, and
functions that allocate and free it; possibly a global init). Use the adapter (P2):

1. Copy [adapter.cpp](adapter.cpp) and [adapter.hpp](adapter.hpp) into the lowest layer that uses the
   library and adapt the four places marked `ADAPT`.
2. Replace every direct call of the library in the program by a call of the adapter. Remove all calls of the
   library's per-thread and global init/finalize functions from the program.
3. Call `finalize()` at most once per phase, and only when the precondition holds (P3): all threads that use
   the adapter are joined or are idle workers of a pool. If you cannot show this, omit the call, unless
   releasing a state of the library has an external effect (see "Exit paths").

The adapter must be the only code that manages the states it owns. Other code may use the explicit-state
interface with its own states; it does not interfere.

**B. The library has only per-thread functions and hidden state.** No adapter is possible. Follow P1 with
[thread_scope.hpp](thread_scope.hpp): one scope object at the start of every API-level thread, and of every
task where the threads are out of reach (oneTBB, parallel algorithms). Then:

- Global init and finalize of the library stay in `main`, outside any parallel construct.
- Do not use a oneTBB task scheduler observer for the per-thread calls: its exit callback is not guaranteed
  for every worker.
- If the per-thread init of the library is idempotent, a repeated call is harmless; if it is not, a second
  call in an initialized thread leaks. The scope handles both.

**C. You maintain a library that wraps another library with per-thread functions** (nested libraries). Case A
or B applies to you as the "program". In addition (L6): your own exported per-thread functions must not
contain an OpenMP worksharing construct such as `single`, and must not perform the global initialization of
the lower library; callers may be threads that do not form one team.

## Ending worker threads on purpose (P4)

Only where resources held by worker threads must be released before the process ends:
`omp_pause_resource_all(omp_pause_hard)` ends the workers of the OpenMP runtimes, and `tbb::finalize` those
of oneTBB. Their thread-exit hooks then run at that point.

Place a hard pause where the process no longer uses OpenMP. The pause shuts the runtime down, and code that
used OpenMP before it can fail after it:

- With Clang and icpx, a parallel region with a `num_threads` clause that follows the pause in the same
  function (also after inlining) makes the process crash or hang, because the function keeps using a thread
  number that it obtained from the runtime before the pause.
- With Clang, a `critical` construct that was executed before the pause crashes when it is executed again
  after it, and `omp_get_thread_num()` crashes when it is the first use of OpenMP after the pause. Both
  happen in any function, and the first one also concerns the libraries that the program calls (LLVM
  issue 154201, open in December 2026).

If OpenMP must be used after a hard pause: call the pause from a function of its own; mark the functions
that use OpenMP afterwards as not inlined (`[[gnu::noinline]]`) or keep them in another translation unit;
let a parallel region be the first use of OpenMP after the pause; and run the code that follows the pause in
the tests with every toolchain.

## Exit paths (P3)

- `exit()` called from a thread other than the main one leaves the state of the main thread.
- If threads may still be inside the library when the process exits, do not finalize; leaving state is
  correct, releasing it is not.
- This holds where the states are only memory. If releasing a state has an external effect (output is
  written, a counter is merged), omitting `finalize()` loses the effect. Make the precondition hold instead:
  join the threads or end the workers (P4) before `finalize()`. For threads that cannot be ended, add a
  function to the adapter that releases the state of the calling thread, and call it at the end of their
  work.

Evidence: `evidence.md`, rules P1 to P4, L6.
