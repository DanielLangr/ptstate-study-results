// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any threads, whatever their kind. The table is built once, by the first
// call. States are not tied to threads: each call takes a state from a pool (building one if the pool is
// empty), uses it exclusively, and returns it; shutdown() releases the pool and the table.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;
inline bool started = false;
inline std::vector<xlib::State*> pool;  // idle states; guarded by mutex

inline xlib::State* acquire() {
  std::lock_guard<std::mutex> lock(mutex);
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
  std::lock_guard<std::mutex> lock(mutex);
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
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::pool) xlib::temp_free(s);
  detail::pool.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
