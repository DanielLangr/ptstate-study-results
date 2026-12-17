// Configuration of tests/scenarios.cpp for the engine compiled into the test program.
// The front end protocol of the engine: no per-thread calls; engine::shutdown() once at the end of main.
#ifndef ENGINE_TEST_CONFIG_HPP
#define ENGINE_TEST_CONFIG_HPP

#include "engine.hpp"

#include "diag.h"

namespace ptstate_test {

inline bool use(long i) { return engine::evaluate(i) == 2 * i + 1; }

inline void thread_begin() {}
inline void thread_end() {}
inline void main_begin() {}
inline void main_end() { engine::shutdown(); }

// States of xlib that exist now (created minus destroyed); xlib_diag_* come from support/diag.h.
inline long live_states() { return xlib_diag_states_alive(); }

// The engine can be used again after main_end(): a later use recreates the table and the states.
constexpr bool reusable_after_end = true;

// The engine may be used after main (from static destructors), also after main_end(): the states are
// reached through a trivial thread-local slot, and the registry is a never-destroyed object.
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
