// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

// Thread-safe for threads of any threading API. No per-thread storage is used: scratch states are kept in
// a shared pool; a call takes one state for its duration and returns it afterwards, so a state is never
// used by two threads at once, and nothing depends on thread-exit hooks or on the lifetime of the thread.
namespace detail {
inline std::mutex mutex;
inline bool started = false;
inline std::vector<xlib::State*> pool;  // idle states; guarded by mutex

// Takes an idle state (preparing xlib on the first call), or builds one.
inline xlib::State* acquire() {
  {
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
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) noexcept {
  try {
    std::lock_guard<std::mutex> lock(mutex);
    pool.push_back(s);
  } catch (...) {
    xlib::temp_free(s);
  }
}

struct Lease {
  xlib::State* s = acquire();
  ~Lease() { release(s); }
};
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  detail::Lease lease;
  return xlib::compute(x, lease.s);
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
