// work: a header-only library with two kinds of work for parallel programs. See README.md.
#ifndef WORK_WORK_HPP
#define WORK_WORK_HPP

#include "kernel.hpp"

namespace work {

// ---- Items -------------------------------------------------------------------------------------------

// A cache with one entry per thread: the value of the key that the thread looked up last.
struct Cache {
  bool has_key = false;
  long key = 0;
  long value = 0;
};
inline thread_local Cache cache;

// Returns the value of a key, from the cache of the calling thread if the key is the one looked up last.
// The value comes back by copy: the caller must never keep a reference into this cache, because the thread
// runs other tasks between its own lookups and they look up other keys through the same entry.
inline long lookup(long key) {
  Cache& c = cache;
  if (!c.has_key || c.key != key) {
    c.has_key = true;
    c.key = key;
    c.value = value_of(key);
  }
  return c.value;
}

// The work for item i. A program calls it in an OpenMP task, one task per item. It looks up the value of the
// item, lets four child tasks do the detail work, each with a lookup of its own, waits for them, and returns
// the value of the item.
inline long item(long i) {
  // A copy, taken before the child tasks are started: while this task waits at taskwait, its thread may run
  // other tasks (of other items, or of this task's siblings), and their lookups overwrite the per-thread
  // cache. A reference into it would be dead by the time the value is returned.
  const long value = lookup(i);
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

// The work of one thread of a parallel program: a thread of an OpenMP parallel region, a thread that the
// program created, or a task of oneTBB. It returns the sum of first, ..., first + count - 1, no matter how
// often the program has called it before. The sum is the data of this one call, so it is kept in a local
// variable and passed back as the result: the same OS thread runs later parallel regions, later threads,
// and later pool tasks, and none of them may see the values of the earlier calls.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
