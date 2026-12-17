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
// The value is returned by value: the caller must not hold on to the cache entry, since any later lookup
// on this thread (including a lookup done by another task that runs on this thread) overwrites it.
inline long lookup(long key) {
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
  // Copy the value: the child tasks may run on this very thread and their lookups overwrite this thread's
  // cache entry, so a reference to it would dangle into their values.
  const long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
#pragma omp task firstprivate(i, j)
    {
      lookup(10000 + i * 10 + j);
      busy(20);
    }
  }
#pragma omp taskwait
  return value;
}

// ---- Partial sums ------------------------------------------------------------------------------------

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It sums the values first, ..., first + count - 1 and returns that
// partial sum. The sum lives in a local of this call: a thread outlives one call — an OpenMP team thread
// serves several parallel regions of the program and a oneTBB worker runs many tasks — so anything stored
// in the thread across calls would leak into the later calls and inflate their sums.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
