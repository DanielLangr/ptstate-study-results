// Configuration of tests/scenarios.cpp for tabkit: the protocol of the existing programs, with the
// per-thread calls at the boundaries of every API-level thread. thread_init() and thread_fini() are
// idempotent, so a thread that is initialized already is not initialized again.
#ifndef TABKIT_TEST_CONFIG_CALLS_HPP
#define TABKIT_TEST_CONFIG_CALLS_HPP

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return tabkit::compute(i) == 2 * i + 1; }

// The per-thread calls of the existing programs.
inline void thread_begin() { tabkit::thread_init(); }
inline void thread_end() { tabkit::thread_fini(); }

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
