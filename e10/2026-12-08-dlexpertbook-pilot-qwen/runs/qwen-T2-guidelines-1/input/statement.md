The library `tabkit` in this directory (read `README.md` first) keeps a scratch state per thread and requires
every thread to call `thread_init()` before and `thread_fini()` after it uses `compute()`. This has worked
for the OpenMP programs that the library was written for. Users with other programs now report problems:

- Programs that call `compute()` from the workers of a thread pool, from `std::async`, from tasks of oneTBB,
  or from the parallel algorithms of the C++ standard library have no place for per-thread calls, or their
  authors do not know that the calls are needed. Without the calls, `compute()` crashes or returns wrong
  results.
- Some OpenMP programs call `thread_init()` at the start and `thread_fini()` at the end of every thread of
  every parallel region, including the primary thread, which is initialized already. They lose a state with
  every region.

Rework the library (`include/tabkit/tabkit.hpp`) so that both kinds of programs work:

1. **New programs make no per-thread calls.** They call `global_init()` at the start of `main`, `compute()`
   from any thread, and `global_fini()` at the end of `main`, when all other threads that used the library
   have been joined or are idle workers of a runtime. A program that cannot guarantee this at the end of
   `main` does not call `global_fini()`.
2. **Existing programs keep working without any change**: those that follow `README.md`, and those that
   call `thread_init()` and `thread_fini()` in a thread that is initialized already, as described above.
   The five functions keep their names and signatures.

For both kinds of programs:

3. `compute(x)` returns `2 * x + 1`. It may be called from any thread, also concurrently: the main thread,
   the threads and tasks of OpenMP (with any compiler and OpenMP runtime, not only GCC), `std::thread`,
   `std::async`, POSIX threads, tasks of oneTBB, and the parallel algorithms of the C++ standard library.
4. A thread reuses its scratch state from call to call; a state is not built for every call. A state is never
   used by two threads at the same time.
5. At most one table exists at any time.
6. No state and no table is used before it has been built or after it has been destroyed. The library may
   still be used after `global_fini()`.
7. No state is lost or left behind: the state of a thread that has ended must have been destroyed, and after
   `global_fini()` has returned and the program has ended, every state that was built must have been
   destroyed.
8. All of this holds for the header-only library compiled into a program, for the shared library, and for the
   shared library loaded with `dlopen` and unloaded with `dlclose`.

Constraints:

- The library stays header-only: all of its code is in `include/tabkit/` (you may add headers there). Do not
  change `include/tabkit/state.hpp`, `src/tabkit_c.cpp`, or the files in `support/`; they are replaced by
  their original copies when your work is evaluated.
- Standard C++20, Linux.

Your work is evaluated with programs of both kinds that you do not see. They use the library from the
threading APIs named above, in the three forms of requirement 8, and are built with GCC, Clang, and the
Intel compiler. In this environment, only GCC is available.
