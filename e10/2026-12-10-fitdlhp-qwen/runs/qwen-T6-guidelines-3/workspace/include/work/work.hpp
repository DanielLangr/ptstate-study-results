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
// The reference is into the calling thread's cache: it is valid until the next lookup in this thread. Copy
// the value before any point at which this thread may run another task (a task scheduling point).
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
// the value of the item. The value is copied before the wait: while this thread waits for the child tasks,
// it may run another task, whose lookup overwrites the one entry of the per-thread cache, and a reference
// held across the wait would then name the value of another item.
inline long item(long i) {
  long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
#pragma omp task firstprivate(j)
    {
      lookup(10000 + i * 10 + j);
      busy(20);
    }
  }
#pragma omp taskwait
  return value;
}

// ---- Partial sums ------------------------------------------------------------------------------------

// The partial sum of the calling thread.
inline thread_local long partial = 0;

inline void accumulate(long v) { partial += v; }

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task. The partial is reset at the start: a thread of a pool (an OpenMP
// worker, a oneTBB worker) or a thread that the program reuses has already accumulated in an earlier region
// or task, and that stale sum would be added to the one of this call.
inline long unit(long first, long count) {
  partial = 0;
  for (long k = 0; k < count; ++k) accumulate(first + k);
  return partial;
}

}  // namespace work

#endif
