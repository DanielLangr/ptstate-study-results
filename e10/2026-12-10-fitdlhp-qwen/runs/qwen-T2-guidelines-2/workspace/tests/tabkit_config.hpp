// Configuration of scenarios.cpp for tabkit (include/tabkit/tabkit.hpp).
#ifndef TABKIT_SCENARIOS_CONFIG_HPP
#define TABKIT_SCENARIOS_CONFIG_HPP

#include "diag.h"

#include "tabkit/tabkit.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return tabkit::compute(i) == 2 * i + 1; }

// tabkit needs no per-thread calls: the state is created at the first use in a thread and released when
// the thread exits and by global_fini().
inline void thread_begin() {}
inline void thread_end() {}

// What the library requires once before its first use.
inline void main_begin() { tabkit::global_init(); }

// What the program does at the end of main.
inline void main_end() { tabkit::global_fini(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return tabkit_diag_states_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
