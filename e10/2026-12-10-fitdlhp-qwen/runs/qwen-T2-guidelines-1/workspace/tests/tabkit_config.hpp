// Configuration of tests/scenarios.cpp for the tabkit library: the style WITHOUT per-thread calls.
// The program calls global_init() at the start of main and global_fini() at the end of main; the
// library creates and releases the scratch state of a thread itself.
#ifndef TABKIT_CONFIG_HPP
#define TABKIT_CONFIG_HPP

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return tabkit::compute(i) == 2 * i + 1; }

// Nothing is required at the boundaries of API-level threads.
inline void thread_begin() {}
inline void thread_end() {}

inline void main_begin() { tabkit::global_init(); }
inline void main_end() { tabkit::global_fini(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return tabkit_diag_states_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
