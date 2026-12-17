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
    c.key = key;
    c.value = value_of(key);
    c.valid = true;
  }
  return c.value;
}

// The work for item i. A program calls it in an OpenMP task, one task per item. It looks up the value of the
// item, lets four child tasks do the detail work, each with a lookup of its own, waits for them, and returns
// the value of the item.
inline long item(long i) {
  // The value is copied out of the thread-local cache before the child tasks are created: the children may
  // run on this thread and their lookups would replace the cached entry, so a reference into the cache would
  // no longer hold the value of the item at the return.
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

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It sums the values first, ..., first + count - 1 and returns that
// partial sum, which the program combines with the partial sums of the other threads and tasks.
//
// The sum is local to the call: the same thread makes many calls over its life (an OpenMP worker reused
// across parallel regions, a oneTBB pool thread), and carrying the sum across calls would return earlier
// sums again.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
