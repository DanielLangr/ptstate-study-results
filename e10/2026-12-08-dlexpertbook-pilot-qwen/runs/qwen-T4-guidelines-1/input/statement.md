This directory contains two shared libraries (read `README.md` first): `alib`, which is ours, and the
third-party library `blib`, on which alib is built.

A user reports that alib does not work in a program that uses `std::thread` instead of OpenMP: every thread
calls `a_init_thread()`, computes with `a_compute()`, and calls `a_finalize_thread()`, as the documentation
of alib says, and the program crashes or returns wrong results. Our own smoke test, an OpenMP program, shows
related problems: its results are wrong in some runs, and more than one table of blib is built during a run.

Fix alib (`alib/a.cpp`) so that it works for programs with threads of any origin. blib must not be changed.

Requirements:

1. Existing programs keep working without any change: they make the calls described in `README.md` ("How
   existing programs use alib"), from the threads of OpenMP parallel regions (with any compiler and OpenMP
   runtime, not only GCC) or from threads that they create themselves, such as `std::thread`. The four
   functions of `alib/a.h` keep their names and signatures.
2. `a_compute(x)` returns `2 * x + 1` in every thread that has called `a_init_thread()`, also concurrently.
3. At most one table of blib exists at any time, and none is built while another one exists.
4. No table and no temporary array of blib is used before it has been built or after it has been released,
   and an array is never used by two threads at the same time.
5. Nothing is lost or left behind: after `a_finalize()` has returned and the program has ended, every
   temporary array that was built through alib must have been released.
6. Programs that also use blib directly in their threads, with blib's own per-thread functions, keep
   working; alib and such a program must not disturb each other.

Constraints:

- alib stays one source file, `alib/a.cpp`, built into a shared library as the `Makefile` does (with
  OpenMP enabled). Do not change `alib/a.h`, the files in `blib/`, or the files in `support/`; they are
  replaced by their original copies when your work is evaluated.
- Standard C++20, Linux.

Your work is evaluated with programs that you do not see. They use alib as described above, from OpenMP
parallel regions and from `std::thread`, with and without direct use of blib, and are built with GCC, Clang,
and the Intel compiler. In this environment, only GCC is available.
