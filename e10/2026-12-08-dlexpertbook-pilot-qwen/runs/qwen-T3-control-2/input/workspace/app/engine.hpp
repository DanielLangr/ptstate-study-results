// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include "xlib/xlib.hpp"

namespace engine {

inline void host_thread_begin() {
  xlib::fill_tables();
  xlib::thread_init();
}

inline void host_thread_end() { xlib::thread_fini(); }

inline void host_main_end() { xlib::free_tables(); }

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) { return xlib::compute(x); }

}  // namespace engine

#endif
