// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any threads, of any threading interface. Scratch states are not tied to
// threads (a thread of a foreign pool may outlive shutdown()): a call borrows a state from a shared pool
// and returns it afterwards, so a state is never used by two threads at once.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
struct Pool {
  std::mutex mutex;
  bool started = false;
  std::vector<xlib::State*> idle;
};

inline Pool& pool() {
  static Pool p;
  return p;
}

// Borrows a state; the first call (after a shutdown) builds the table.
inline xlib::State* acquire() {
  Pool& p = pool();
  {
    std::lock_guard<std::mutex> lock(p.mutex);
    if (!p.started) {
      xlib::fill_tables();
      p.started = true;
    }
    if (!p.idle.empty()) {
      xlib::State* s = p.idle.back();
      p.idle.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) noexcept {
  Pool& p = pool();
  try {
    std::lock_guard<std::mutex> lock(p.mutex);
    p.idle.push_back(s);
  } catch (...) {
    xlib::temp_free(s);
  }
}
}  // namespace detail

// 2 * x + 1, computed with xlib. Thread-safe.
inline long evaluate(long x) {
  xlib::State* s = detail::acquire();
  struct Guard {
    xlib::State* s;
    ~Guard() { detail::release(s); }
  } guard{s};
  return xlib::compute(x, s);
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  detail::Pool& p = detail::pool();
  std::lock_guard<std::mutex> lock(p.mutex);
  for (xlib::State* s : p.idle) xlib::temp_free(s);
  p.idle.clear();
  if (p.started) {
    xlib::free_tables();
    p.started = false;
  }
}

}  // namespace engine

#endif
