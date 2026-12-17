// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// Thread safety: evaluate() may be called concurrently from threads of any API (std::thread, pthreads,
// OpenMP, ...). Nothing is tied to the calling thread (no thread_local state, no thread_init/thread_fini):
// the xlib scratch states are explicit objects kept in a pool, and a call borrows one for its duration.
// This is portable because OpenMP/foreign pool threads may never exit and thread-local destructors would
// not run in a controlled way. shutdown() must not run concurrently with evaluate().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mu;
inline bool started = false;
inline std::vector<xlib::State*> pool;  // idle states

inline xlib::State* acquire() {
  {
    std::lock_guard<std::mutex> lock(mu);
    if (!started) {
      xlib::fill_tables();
      started = true;
    }
    if (!pool.empty()) {
      xlib::State* s = pool.back();
      pool.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();  // expensive: outside the lock
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mu);
  pool.push_back(s);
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
  std::lock_guard<std::mutex> lock(detail::mu);
  for (xlib::State* s : detail::pool) xlib::temp_free(s);
  detail::pool.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
