// Configuration of tests/scenarios.cpp for tabkit: the protocol without per-thread calls. The library
// creates the scratch state at the first use of a thread and releases it in global_fini().
#ifndef TABKIT_TEST_CONFIG_NOCALL_HPP
#define TABKIT_TEST_CONFIG_NOCALL_HPP

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return tabkit::compute(i) == 2 * i + 1; }

// The library requires no per-thread calls.
inline void thread_begin() {}
inline void thread_end() {}

// The library requires global_init() once before its first use.
inline void main_begin() { tabkit::global_init(); }

// Process-level finalization at the end of main.
inline void main_end() { tabkit::global_fini(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return tabkit_diag_states_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
