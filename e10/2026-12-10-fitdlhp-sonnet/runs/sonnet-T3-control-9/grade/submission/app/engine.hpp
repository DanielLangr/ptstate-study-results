// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
// Thread-safe and independent of thread identity: a state is taken from a pool for the duration of one
// call (xlib's explicit-state interface), so any threading interface and short-lived threads work.
inline std::mutex mtx;
inline bool started = false;
inline std::vector<xlib::State*> pool;  // idle states
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. May be called from any number of threads.
inline long evaluate(long x) {
  xlib::State* s = nullptr;
  {
    std::lock_guard<std::mutex> lock(detail::mtx);
    if (!detail::started) {
      xlib::fill_tables();
      detail::started = true;
    }
    if (!detail::pool.empty()) {
      s = detail::pool.back();
      detail::pool.pop_back();
    }
  }
  if (s == nullptr) s = xlib::temp_alloc();
  const long r = xlib::compute(x, s);
  {
    std::lock_guard<std::mutex> lock(detail::mtx);
    detail::pool.push_back(s);
  }
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mtx);
  for (xlib::State* s : detail::pool) xlib::temp_free(s);
  detail::pool.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
