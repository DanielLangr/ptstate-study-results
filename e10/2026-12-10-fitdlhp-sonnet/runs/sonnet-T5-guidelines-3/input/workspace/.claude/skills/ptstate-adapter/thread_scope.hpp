// Scope for a library that has per-thread init/finalize functions and NO explicit-state interface
// (guideline P1). Create one object at the start of every API-level thread that uses the library:
//
//   int main() { ylib_scope s; ... }                        // the sequential part
//   #pragma omp parallel
//   { ylib_scope s; ... }                                   // every thread of every parallel region
//   std::thread t([] { ylib_scope s; ... });                // every thread function
//   tbb::parallel_for(..., [](int i) { ylib_scope s; ... }) // every task, where threads are out of reach
//
// The counter makes a nested scope a no-op, so a thread that is already initialized (the primary thread of
// a team after a use in the sequential part) is not initialized again.
//
// Do not keep a scope alive across a task scheduling point in an UNTIED task: the task may resume in
// another thread, and the scope would then finalize a thread that it did not initialize.
#ifndef YLIB_THREAD_SCOPE_HPP
#define YLIB_THREAD_SCOPE_HPP

#include "ylib.h"  // ADAPT: the library; ylib_thread_init() and ylib_thread_free() below

class ylib_scope {
  static int& depth() {
    static thread_local int d = 0;  // trivial type, constant initialization
    return d;
  }

 public:
  ylib_scope() {
    if (depth()++ == 0) ylib_thread_init();
  }
  ~ylib_scope() {
    if (--depth() == 0) ylib_thread_free();
  }
  ylib_scope(const ylib_scope&) = delete;
  ylib_scope& operator=(const ylib_scope&) = delete;
};

#endif
