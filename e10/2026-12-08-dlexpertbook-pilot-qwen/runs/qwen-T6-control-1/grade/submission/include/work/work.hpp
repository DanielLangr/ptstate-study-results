// work: a header-only library with two kinds of work for parallel programs. See README.md.
#ifndef WORK_WORK_HPP
#define WORK_WORK_HPP

#include "kernel.hpp"

namespace work {

// ---- Items -------------------------------------------------------------------------------------------

// A cache with one entry per thread: the value of the key that the thread looked up last.
struct Cache {
  bool valid = false;
  long key = 0;
  long value = 0;
};
inline thread_local Cache cache;

// Returns the value of a key, from the cache of the calling thread if the key is the one looked up last.
inline long& lookup(long key) {
  Cache& c = cache;
  if (!c.valid || c.key != key) {
    c.valid = true;
    c.key = key;
    c.value = value_of(key);
  }
  return c.value;
}

// The work for item i. A program calls it in an OpenMP task, one task per item. It looks up the value of
// the item, lets four child tasks do the detail work, each with a lookup of its own, waits for them, and
// returns the value of the item.
//
// The value is kept in a local variable, not in a reference to this thread's cache entry: while the task
// waits at taskwait it is only suspended, so this thread may run other tasks (its own children, or other
// tasks of the team), and each of their lookups would overwrite that cache entry.
inline long item(long i) {
  long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
#pragma omp task
    {
      // Declared inside the task, so it is private to the child and its initializer is evaluated when the
      // task is generated; the loop variable j is shared with the children and changes after each
      // generation, so it must not be read when the child runs.
      long key = 10000 + i * 10 + j;
      lookup(key);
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
// the partial sum of this thread or task, no matter how often the thread has called it before: threads (and
// oneTBB tasks) outlive a single call, so the partial sum is reset on each call.
inline long unit(long first, long count) {
  partial = 0;
  for (long k = 0; k < count; ++k) accumulate(first + k);
  return partial;
}

}  // namespace work

#endif
