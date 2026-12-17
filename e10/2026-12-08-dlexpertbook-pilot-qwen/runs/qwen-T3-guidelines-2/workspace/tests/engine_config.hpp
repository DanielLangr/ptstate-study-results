// Configuration of tests/scenarios.cpp for the computing layer of this program (app/engine.hpp).
#ifndef ENGINE_CONFIG_HPP
#define ENGINE_CONFIG_HPP

#include "engine.hpp"

extern "C" long xlib_diag_states_alive(void);  // support/diag.h, linked from libxlib_diag

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return engine::evaluate(i) == 2 * i + 1; }

// What the library requires at the start and at the end of every API-level thread.
inline void thread_begin() { engine::host_thread_begin(); }
inline void thread_end() { engine::host_thread_end(); }

// What the library requires once before its first use (nothing).
inline void main_begin() {}

// What the program does at the end of main: process-level and global finalization.
inline void main_end() { engine::host_main_end(); }

// States that exist now (created minus released), counted by the diagnostics layer (T3).
inline long live_states() { return xlib_diag_states_alive(); }

// The layer can be used again after main_end().
constexpr bool reusable_after_end = true;

// The layer may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
