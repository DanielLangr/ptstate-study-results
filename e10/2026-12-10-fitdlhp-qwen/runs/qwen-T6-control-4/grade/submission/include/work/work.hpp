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
//
// The looked-up value is copied, not referenced: lookup() returns into the thread-local cache of the thread
// that is running the task, and a task suspended at taskwait is not bound to that thread (other tasks run on
// it and overwrite its cache, and an untied task may be resumed on another one).
inline long item(long i) {
  const long value = lookup(i);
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

// The partial sum accumulated by the current unit() call on the calling thread.
inline thread_local long partial = 0;

inline void accumulate(long v) { partial += v; }

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task.
//
// partial is reset at the start of each call: threads are reused across OpenMP parallel regions and oneTBB
// worker threads serve many tasks, so accumulating across calls would add earlier calls to the result.
inline long unit(long first, long count) {
  partial = 0;
  for (long k = 0; k < count; ++k) accumulate(first + k);
  return partial;
}

}  // namespace work

#endif
