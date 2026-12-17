// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// Thread-agnostic: no per-thread state is kept (threads may come from any API, and pool threads may
// outlive shutdown()). Scratch states of xlib are leased per call from a mutex-guarded pool.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mtx;
inline bool started = false;
inline std::vector<xlib::State*> idle;

inline xlib::State* acquire() {
  std::lock_guard<std::mutex> lock(mtx);
  if (!started) {
    xlib::fill_tables();
    started = true;
  }
  if (!idle.empty()) {
    xlib::State* s = idle.back();
    idle.pop_back();
    return s;
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mtx);
  idle.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Callable from any thread.
inline long evaluate(long x) {
  xlib::State* s = detail::acquire();
  const long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mtx);
  for (xlib::State* s : detail::idle) xlib::temp_free(s);
  detail::idle.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
