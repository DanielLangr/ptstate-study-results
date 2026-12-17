// Configuration of scenarios.cpp for the work library (see skill ptstate-tests).
#ifndef PTSTATE_TEST_WORK_CONFIG_HPP
#define PTSTATE_TEST_WORK_CONFIG_HPP

#include "work/work.hpp"

namespace ptstate_test {

// One call that uses the per-thread state: the work for item i and the partial sum of this thread or task.
// Return false if a result is wrong.
inline bool use(long i) {
  if (work::item(i) != work::value_of(i)) return false;
  return work::unit(i, 3) == 3 * i + 3;
}

// The library needs no calls at the boundaries of API-level threads or at the end of main: its state is
// self-contained (a copy in item(), a reset at the start of every unit()).
inline void thread_begin() {}
inline void thread_end() {}
inline void main_begin() {}
inline void main_end() {}

// The library's per-thread state (one cache entry, one partial sum) is trivial and has no external effect:
// nothing is created or released, so nothing is left and there is nothing to count.
inline long live_states() { return 0; }

// There is no finalization, so the library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The state is trivial thread_local data: it is also usable after main, from a static destructor.
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
