// Configuration of scenarios.cpp for the computing layer built as a shared library (libengine.so),
// through its C interface, as a separately built front end uses it.
#ifndef PTSTATE_TEST_ENGINE_CONFIG_C_HPP
#define PTSTATE_TEST_ENGINE_CONFIG_C_HPP

#include "diag.h"

extern "C" {
long engine_evaluate(long x);
void engine_shutdown();
}

namespace ptstate_test {

inline bool use(long i) { return engine_evaluate(i) == 2 * i + 1; }

inline void thread_begin() {}
inline void thread_end() {}
inline void main_begin() {}
inline void main_end() { engine_shutdown(); }

inline long live_states() { return xlib_diag_states_alive(); }

constexpr bool reusable_after_end = true;
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
