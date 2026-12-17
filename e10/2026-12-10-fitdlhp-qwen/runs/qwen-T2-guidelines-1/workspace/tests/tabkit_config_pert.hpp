// Configuration of tests/scenarios.cpp for the tabkit library: the style WITH per-thread calls, as the
// old programs do it. thread_init() may be called in a thread that is initialized already, and
// thread_fini() more than once: both are no-ops then.
#ifndef TABKIT_CONFIG_PERT_HPP
#define TABKIT_CONFIG_PERT_HPP

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return tabkit::compute(i) == 2 * i + 1; }

inline void thread_begin() { tabkit::thread_init(); }
inline void thread_end() { tabkit::thread_fini(); }

inline void main_begin() { tabkit::global_init(); tabkit::thread_init(); }
inline void main_end() {
  tabkit::thread_fini();
  tabkit::global_fini();
}

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return tabkit_diag_states_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
