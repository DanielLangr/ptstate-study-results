// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called concurrently from threads created by any threading API. It does not use
// per-thread state of xlib (thread_init/thread_fini, whose lifetime would be tied to OS thread exit,
// which not every API guarantees or orders against shutdown()). Instead, scratch states are built with
// xlib's explicit-state interface and kept in a pool: a call borrows a state for its duration.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;                   // guards the table's lifetime and the pool
inline std::atomic<bool> started{false};   // the table exists
inline std::vector<xlib::State*> pool;     // idle states

inline void start() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!started.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    started.store(true, std::memory_order_release);
  }
}

inline xlib::State* acquire() {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!pool.empty()) {
      xlib::State* s = pool.back();
      pool.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mutex);
  pool.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Thread-safe.
inline long evaluate(long x) {
  if (!detail::started.load(std::memory_order_acquire)) detail::start();
  xlib::State* s = detail::acquire();
  const long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when
// no other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::pool) xlib::temp_free(s);
  detail::pool.clear();
  if (detail::started.load(std::memory_order_relaxed)) {
    xlib::free_tables();
    detail::started.store(false, std::memory_order_release);
  }
}

}  // namespace engine

#endif
