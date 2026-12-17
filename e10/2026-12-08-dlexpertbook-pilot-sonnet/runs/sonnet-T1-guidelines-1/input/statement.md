The library `numkit` in this directory (read `README.md` first) has one function,
`numkit::compute(State&, const Table&, long)`, for which the caller has to provide the global table and a
scratch state.

Users ask for a function that needs neither:

```cpp
long numkit::compute(long x);
```

The library itself provides the table and, for the calling thread, a scratch state. The C interface of the
shared library (`src/numkit_c.cpp`) and the smoke test (`tests/smoke.cpp`) already refer to this function, so
they do not build until it exists.

Implement it in `include/numkit/numkit.hpp`.

Requirements:

1. `compute(x)` returns the same value as the function with explicit arguments. It may be called from any
   thread, also concurrently: the main thread, the threads and tasks of OpenMP (with any compiler and OpenMP
   runtime, not only GCC), `std::thread`, `std::async`, POSIX threads, tasks of oneTBB, and the parallel
   algorithms of the C++ standard library.
2. A thread reuses its scratch state from call to call; a state is not built for every call. A state is never
   used by two threads at the same time.
3. At most one table exists at any time.
4. No state and no table is used before it has been built or after it has been destroyed.
5. No state is lost or left behind: the state of a thread that has ended must have been destroyed, and after
   `host_main_end()` has returned and the program has ended, every state that was built must have been
   destroyed.
6. All of this holds for the header-only library compiled into a program, for the shared library, and for the
   shared library loaded with `dlopen` and unloaded with `dlclose`.
7. Host programs make exactly the calls described in `README.md` ("Calls made by host programs"). You decide
   what `host_thread_begin()`, `host_thread_end()`, and `host_main_end()` do; you cannot require any other
   call from the programs.

Constraints:

- The library stays header-only: all of its code is in `include/numkit/` (you may add headers there). Do not
  change `include/numkit/state.hpp`, `src/numkit_c.cpp`, or the files in `support/`; they are replaced by
  their original copies when your work is evaluated.
- Standard C++20, Linux.

Your work is evaluated with programs that you do not see. They use the library from the threading APIs named
above, in the three forms of requirement 6, and are built with GCC, Clang, and the Intel compiler. In this
environment, only GCC is available.
