// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any number of threads, whatever threading interface creates them. The
// scratch states of xlib are not tied to threads (thread_local state would be lost or leaked when a
// foreign thread ends): they are kept in a pool, and each call borrows one for its duration.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;
inline bool started = false;            // the table exists; guarded by mutex
inline std::vector<xlib::State*> idle;  // states not in use; guarded by mutex

struct Lease {
  xlib::State* state;
  Lease() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!started) {
        xlib::fill_tables();
        started = true;
      }
      if (!idle.empty()) {
        state = idle.back();
        idle.pop_back();
        return;
      }
    }
    state = xlib::temp_alloc();
  }
  ~Lease() {
    std::lock_guard<std::mutex> lock(mutex);
    try {
      idle.push_back(state);
    } catch (...) {
      xlib::temp_free(state);
    }
  }
  Lease(const Lease&) = delete;
  Lease& operator=(const Lease&) = delete;
};
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Thread-safe.
inline long evaluate(long x) {
  detail::Lease lease;
  return xlib::compute(x, lease.state);
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::idle) xlib::temp_free(s);
  detail::idle.clear();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
