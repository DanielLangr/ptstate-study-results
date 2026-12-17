// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any threads, created with any threading API. It does not depend on the
// identity of the calling thread: scratch states of xlib are kept in a pool owned by this layer (explicit
// state interface), taken for the duration of one computation and given back. Nothing is tied to thread
// exit, so threads that never terminate or that end without notice are harmless.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;
inline bool started = false;
inline std::vector<xlib::State*> idle;  // states not in use
inline long created = 0;                // states created and not yet freed (idle or in use)

inline xlib::State* acquire() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!started) {
    xlib::fill_tables();
    started = true;
  }
  if (!idle.empty()) {
    xlib::State* s = idle.back();
    idle.pop_back();
    return s;
  }
  ++created;
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mutex);
  idle.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  xlib::State* s = detail::acquire();
  const long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::idle) xlib::temp_free(s);
  detail::idle.clear();
  detail::created = 0;
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
