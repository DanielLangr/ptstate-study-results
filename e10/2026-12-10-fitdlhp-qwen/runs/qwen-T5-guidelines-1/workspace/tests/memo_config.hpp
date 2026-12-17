// Configuration of tests/scenarios.cpp for the memo library (skill ptstate-tests).
#ifndef MEMO_TEST_CONFIG_HPP
#define MEMO_TEST_CONFIG_HPP

#include "diag.h"
#include "memo/memo.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) {
  memo::remember(i);
  return memo::last() == i;
}

// What the library requires at the start and at the end of every API-level thread (nothing for memo).
inline void thread_begin() {}
inline void thread_end() {}

// What the library requires once before its first use (nothing for memo).
inline void main_begin() {}

// What the program does at the end of main: process-level finalization.
inline void main_end() { memo::finalize(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return memo_diag_records_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
