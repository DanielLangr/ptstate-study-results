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
  // A copy, not a reference: while the child tasks run, this thread may be scheduled onto other tasks, whose
  // lookups would replace the cache entry of this thread.
  long value = lookup(i);
  for (long j = 0; j < 4; ++j) {
    // j is firstprivate: a task's variables are shared by default, and the loop of the parent would
    // otherwise race with the j read by a child task that runs late or on another thread.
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

// The running sum of the values accumulated on the calling thread.
inline thread_local long partial = 0;

inline void accumulate(long v) { partial += v; }

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It sums the values first, ..., first + count - 1 and returns the
// partial sum of this call.
inline long unit(long first, long count) {
  // A local sum, not a running one: the same thread may call this over and over (OpenMP reuses its thread
  // teams across regions, and a task scheduler runs many tasks on each of its worker threads), and every
  // call must return the sum of its own values only.
  long sum = 0;
  for (long k = 0; k < count; ++k) {
    sum += first + k;
    accumulate(first + k);
  }
  return sum;
}

}  // namespace work

#endif
