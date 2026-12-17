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
// The looked-up value must be copied, not kept as a reference into the cache: while item() waits in taskwait,
// the waiting thread keeps running queued tasks, and any of them may be a child (or a sibling) whose lookup
// replaces the entry the reference points to.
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
// program created, or a task of oneTBB. It accumulates the values first, ..., first + count - 1 and returns
// the partial sum of this thread or task.
//
// The sum must be local to the call: a thread that is reused across calls (a thread of an OpenMP team that
// spans several parallel regions, a worker thread of oneTBB that runs many tasks) must not keep adding the
// values of an earlier unit to the sum of a later one.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
