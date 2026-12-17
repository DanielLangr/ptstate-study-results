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
// the value of the item. The value is copied out of the cache before the child tasks run, because any of
// them may be executed by the calling thread itself, and its lookup would then overwrite the calling
// thread's cache entry, which the reference into it would end up reading.
inline long item(long i) {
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
// program created, or a task of oneTBB. It returns the sum of first, ..., first + count - 1, computed for
// this call alone. The sum must not be kept in per-thread state: the threads and task runners of a program
// are reused, so the result of a call must not depend on the calls that this thread or task made before.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
