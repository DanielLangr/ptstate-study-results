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
  // why a copy, not the reference returned by lookup(): the child tasks run lookups in this thread's cache,
  // and a task may run in this very thread (tied tasks) or resume this one in another thread (untied tasks),
  // so the reference into the cache is not valid at the taskwait. A copy taken before the child tasks is.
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

// The partial sum of the calling thread.
inline thread_local long partial = 0;

inline void accumulate(long v) { partial += v; }

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task.
inline long unit(long first, long count) {
  // why a reset: the pool threads of OpenMP and oneTBB outlive one call. Without it, a thread that ran a
  // previous parallel region or oneTBB task would return this call's values plus the ones it accumulated
  // before. Each call is the work of one thread or task, so it starts from an empty accumulator.
  partial = 0;
  for (long k = 0; k < count; ++k) accumulate(first + k);
  return partial;
}

}  // namespace work

#endif
