// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

// Thread safety: evaluate() may be called from any thread, however the front end creates its threads
// (threads may come and go, or tasks may migrate between threads). Scratch states are therefore not tied
// to threads: one is taken from a shared pool for the duration of a call, using xlib's interface with
// explicit state, and shutdown() releases them all, whichever thread created them.
namespace detail {
inline std::mutex mtx;
inline bool started = false;
inline std::vector<xlib::State*> pool;  // idle states

inline xlib::State* acquire() {
  std::lock_guard<std::mutex> lock(mtx);
  if (!started) {
    xlib::fill_tables();
    started = true;
  }
  if (!pool.empty()) {
    xlib::State* s = pool.back();
    pool.pop_back();
    return s;
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mtx);
  pool.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  struct Lease {
    xlib::State* s = detail::acquire();
    ~Lease() { detail::release(s); }
  } lease;
  return xlib::compute(x, lease.s);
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
