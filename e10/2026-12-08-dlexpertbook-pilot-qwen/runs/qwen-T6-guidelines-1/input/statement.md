The header-only library `work` in this directory (read `README.md` first) is used by parallel programs, and
their results are sometimes wrong:

- `work::item(i)` sometimes returns the value of another item.
- `work::unit(first, count)` sometimes returns a sum that is too large. Users see it in programs with more
  than one OpenMP parallel region and in programs that call `unit()` in the tasks of a oneTBB algorithm; a
  program that creates a new `std::thread` for every call has not shown it.

Find the causes and fix the library (`include/work/work.hpp`).

Requirements:

1. `item(i)` returns `work::value_of(i)` whenever it is called as `README.md` describes: in an OpenMP task,
   tied or untied, one task per item, with any compiler and OpenMP runtime, not only GCC.
2. `unit(first, count)` returns the sum of `first, ..., first + count - 1` in every thread of every OpenMP
   parallel region, in every thread that a program creates, and in every task of a oneTBB algorithm, however
   often the program has called it before.
3. `item()` and `unit()` keep their names and signatures, and `item()` keeps its structure: the lookup of the
   item, four child tasks with one lookup each, and the wait for them. Lookups keep going through the cache
   (`lookup()`), since computing a value is expensive.

Constraints:

- The library stays header-only: all of its code is in `include/work/` (you may add headers there). Do not
  change `include/work/kernel.hpp`; it is replaced by its original copy when your work is evaluated.
- Standard C++20 with OpenMP, Linux.

Your work is evaluated with programs that you do not see. They call the two functions as described above and
are built with GCC, Clang, and the Intel compiler. In this environment, only GCC is available.
