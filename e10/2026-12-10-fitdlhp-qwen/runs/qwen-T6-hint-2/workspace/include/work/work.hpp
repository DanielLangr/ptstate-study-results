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
// The cache has one entry, so the next lookup() of the same thread reuses it: the returned reference is
// valid only until then. A caller that needs the value later must copy it out.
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
  // Copy the value out of the cache: the reference is invalidated by the next lookup() of this thread, and
  // there will be such lookups before item() returns. While item() waits for the children, the thread may
  // run other tasks (the children themselves, or the tasks of other items), and their lookups reuse the
  // cache entry the reference points to.
  long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
    // Give each task its own copy of j: the loop counter is still incremented after the tasks are created,
    // so a shared capture would let a task read a later value of it.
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

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task, which the program combines with the others.
//
// The accumulation is local to the call, not shared across calls: the same thread or oneTBB worker serves
// many calls (later parallel regions, later tasks), and each call must return only its own partial sum.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
