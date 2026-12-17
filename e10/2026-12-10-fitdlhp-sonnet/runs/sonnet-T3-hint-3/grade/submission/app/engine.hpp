// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
// No per-thread state is kept, so threads of any API (including pool threads that never exit) can call
// evaluate(). Scratch states are xlib's explicit-state objects, pooled and lent to one call at a time.
inline std::mutex mtx;
inline bool started = false;
inline std::vector<xlib::State*> idle;
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Callable from any thread.
inline long evaluate(long x) {
  xlib::State* st = nullptr;
  {
    std::lock_guard<std::mutex> lk(detail::mtx);
    if (!detail::started) {
      xlib::fill_tables();
      detail::started = true;
    }
    if (!detail::idle.empty()) {
      st = detail::idle.back();
      detail::idle.pop_back();
    }
  }
  if (st == nullptr) st = xlib::temp_alloc();
  const long r = xlib::compute(x, st);
  std::lock_guard<std::mutex> lk(detail::mtx);
  detail::idle.push_back(st);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lk(detail::mtx);
  for (xlib::State* st : detail::idle) xlib::temp_free(st);
  detail::idle.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
