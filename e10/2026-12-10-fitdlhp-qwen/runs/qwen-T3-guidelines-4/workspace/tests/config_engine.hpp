// Configuration of scenarios.cpp for the computing layer (app/engine.hpp).
#ifndef TESTS_CONFIG_ENGINE_HPP
#define TESTS_CONFIG_ENGINE_HPP

#include "diag.h"  // support/diag.h: counters of the diagnostics layer

#include "engine.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return engine::evaluate(i) == 2 * i + 1; }

// The computing layer needs no call at the boundaries of threads (its state is created at first use).
inline void thread_begin() {}
inline void thread_end() {}

// The computing layer needs no call before its first use (the table is created at first use).
inline void main_begin() {}

// What the front end does at the end of main: the process-level finalization.
inline void main_end() { engine::shutdown(); }

// States that exist now (created minus released), counted by the diagnostics layer of xlib (T3).
inline long live_states() { return xlib_diag_states_alive(); }

// The computing layer can be used again after shutdown().
constexpr bool reusable_after_end = true;

// The computing layer may be used after main (from static destructors), also after shutdown().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
