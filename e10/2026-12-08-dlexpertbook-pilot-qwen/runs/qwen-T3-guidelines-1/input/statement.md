The program in this directory (read `README.md` first) computes with the third-party library `xlib`, which
keeps a scratch state per thread. Until now, the program has computed in one thread only. It is being
parallelized, and its computing layer (`app/engine.hpp`) and its batch front end (`app/batch.cpp`) have to
follow.

Do two things:

1. **Parallelize the batch front end.** `batch ITEMS THREADS` evaluates the items with a pool of `THREADS`
   worker threads (`std::thread`) and prints the same line as now. With `THREADS` equal to 1, it may compute
   in the main thread.
2. **Make the computing layer work for all front ends.** `engine::evaluate(x)` is called from threads of any
   origin, also concurrently: the main thread, the threads and tasks of OpenMP (with any compiler and OpenMP
   runtime, not only GCC), `std::thread`, `std::async`, POSIX threads, tasks of oneTBB, and the parallel
   algorithms of the C++ standard library. The front ends make exactly the calls described in `README.md`
   ("Calls made by front ends"). You decide what `host_thread_begin()`, `host_thread_end()`, and
   `host_main_end()` do; you cannot require any other call from the front ends. Your batch front end follows
   the same rules.

Requirements for the computing layer with every front end:

3. `evaluate(x)` returns `2 * x + 1`.
4. A thread reuses its scratch state from call to call; a state is not built for every call. A state is never
   used by two threads at the same time.
5. At most one table of xlib exists at any time.
6. No state and no table is used before it has been built or after it has been released.
7. No state is lost or left behind: the state of a thread that has ended must have been released, and after
   `host_main_end()` has returned and the program has ended, every state that was built must have been
   released.
8. All of this holds for the computing layer compiled into a front end and for the shared library
   (`app/engine_c.cpp`).

Constraints:

- xlib must not be changed, and the computing layer stays header-only: all of its code is in `app/` (you may
  add headers there). Do not change `third_party/`, `app/engine_c.cpp`, or the files in `support/`; they are
  replaced by their original copies when your work is evaluated.
- Standard C++20, Linux.

Your work is evaluated with your batch front end and with front ends that you do not see. They use the
computing layer from the threading APIs named above, in the two forms of requirement 8, and are built with
GCC, Clang, and the Intel compiler. In this environment, only GCC is available.
