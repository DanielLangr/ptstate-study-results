// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any number of threads, whatever threading interface creates them. The
// layer does not rely on per-thread state of xlib (threads are not known to it and may be pooled or
// short-lived): it keeps a pool of explicit xlib states, and each call borrows one for its duration.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;                 // guards everything below
inline bool started = false;             // the global table exists
inline std::vector<xlib::State*> idle;   // states not in use
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  xlib::State* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(detail::mutex);
    if (!detail::started) {
      xlib::fill_tables();
      detail::started = true;
    }
    if (!detail::idle.empty()) {
      state = detail::idle.back();
      detail::idle.pop_back();
    }
  }
  if (state == nullptr) state = xlib::temp_alloc();  // expensive: outside the lock
  const long r = xlib::compute(x, state);
  {
    std::lock_guard<std::mutex> lock(detail::mutex);
    detail::idle.push_back(state);
  }
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::idle) xlib::temp_free(s);
  detail::idle.clear();
  detail::idle.shrink_to_fit();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
