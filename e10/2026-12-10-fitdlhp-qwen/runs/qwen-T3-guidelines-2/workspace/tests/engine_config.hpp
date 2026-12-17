// Configuration of scenarios.cpp for the computing layer (app/engine.hpp): the layer owns the
// per-thread states of xlib, so a program makes no per-thread call; it calls evaluate() from any
// thread and shutdown() once at the end of main.
#ifndef PTSTATE_TEST_ENGINE_CONFIG_HPP
#define PTSTATE_TEST_ENGINE_CONFIG_HPP

#include "engine.hpp"
#include "diag.h"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return engine::evaluate(i) == 2 * i + 1; }

// The layer needs no per-thread call (L2): created at first use in the thread, released by the
// layer when the thread ends or in shutdown().
inline void thread_begin() {}
inline void thread_end() {}

// The layer needs no call before its first use: the table is created at first use.
inline void main_begin() {}

// What the program does at the end of main.
inline void main_end() { engine::shutdown(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return xlib_diag_states_alive(); }

// The layer can be used again after main_end(), also after main (L2, L3, L5).
constexpr bool reusable_after_end = true;
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
