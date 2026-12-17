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
//
// Returns the value by value: this thread can run other tasks (such as tasks that item() below waits for)
// at any time, and each of them may look up a different key and overwrite this thread's single cache
// entry. A reference into the cache would not stay valid for the caller.
inline long lookup(long key) {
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
  // Copy the value: while this thread waits for the child tasks below, the runtime may run other tasks on
  // it, and they overwrite this thread's cache entry (which item() must not see).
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
// program created, or a task of oneTBB. It returns the sum of first, ..., first + count - 1.
//
// The sum is computed for each call: the same thread may call unit() many times (in every thread of every
// parallel region, in every task of a oneTBB algorithm), and every call must return only the sum of its own
// range. State that survives between calls on one thread (a thread-local running total) would make a later
// call return a sum that is too large.
inline long unit(long first, long count) {
  long sum = 0;
  for (long k = 0; k < count; ++k) sum += first + k;
  return sum;
}

}  // namespace work

#endif
