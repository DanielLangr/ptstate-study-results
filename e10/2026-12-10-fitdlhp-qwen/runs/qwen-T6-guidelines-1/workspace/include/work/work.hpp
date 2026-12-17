// work: a header-only library with two kinds of work for parallel programs. See README.md.
#ifndef WORK_WORK_HPP
#define WORK_WORK_HPP

#include "kernel.hpp"

namespace work {

// ---- Items -------------------------------------------------------------------------------------------

// A cache with one entry per thread: the value of the key that the thread looked up last.
struct Cache {
  long key = -1;
  long value = 0;
};
inline thread_local Cache cache;

// Returns the value of a key, from the cache of the calling thread if the key is the one looked up last.
inline long& lookup(long key) {
  Cache& c = cache;
  if (c.key != key) {
    c.key = key;
    c.value = value_of(key);
  }
  return c.value;
}

// The work for item i. A program calls it in an OpenMP task, one task per item. It looks up the value of the
// item, lets four child tasks do the detail work, each with a lookup of its own, waits for them, and returns
// the value of the item.
inline long item(long i) {
  // Copy the value before the scheduling point below: while the task waits, this OS thread runs other
  // tasks (the child tasks, or items for other keys), and their lookups replace the entry of this
  // thread's cache; a reference held across the taskwait would then read the value of another item.
  long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
#pragma omp task
    {
      lookup(10000 + i * 10 + j);
      busy(20);
    }
  }
#pragma omp taskwait
  return value;
}

// ---- Partial sums ------------------------------------------------------------------------------------

// The partial sum that unit() accumulates in the calling thread until it returns it.
inline thread_local long partial = 0;

inline void accumulate(long v) { partial += v; }

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task.
inline long unit(long first, long count) {
  // Reset the partial sum: the OS thread may have already run another API-level thread or task of the
  // program that called unit() (a later parallel region, another task of a oneTBB algorithm), and its
  // sum must not leak into this one.
  partial = 0;
  for (long k = 0; k < count; ++k) accumulate(first + k);
  return partial;
}

}  // namespace work

#endif
