// Configuration of tests/scenarios.cpp for the engine as a shared library (app/engine_c.cpp, libengine.so):
// front ends built separately call engine_evaluate() and engine_shutdown() through the C interface.
#ifndef ENGINE_SO_TEST_CONFIG_HPP
#define ENGINE_SO_TEST_CONFIG_HPP

extern "C" long engine_evaluate(long x);
extern "C" void engine_shutdown();

#include "diag.h"

namespace ptstate_test {

inline bool use(long i) { return engine_evaluate(i) == 2 * i + 1; }

inline void thread_begin() {}
inline void thread_end() {}
inline void main_begin() {}
inline void main_end() { engine_shutdown(); }

// States of xlib that exist now (created minus destroyed); xlib_diag_* come from support/diag.h, the same
// instance of the diagnostics layer as the one libengine.so uses.
inline long live_states() { return xlib_diag_states_alive(); }

constexpr bool reusable_after_end = true;
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
