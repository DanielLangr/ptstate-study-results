// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
// All shared state is guarded by `lock`. Scratch states are not tied to threads: a computing thread takes
// one from the pool (building it when the pool is empty) and puts it back, so shutdown(), called from any
// thread, can release them all, whatever threading interface the front end uses.
inline std::mutex lock;
inline std::atomic<bool> started{false};
inline std::vector<xlib::State*> pool;  // idle states

inline void start() {
  std::lock_guard<std::mutex> g(lock);
  if (!started.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    started.store(true, std::memory_order_release);
  }
}

inline xlib::State* acquire() {
  {
    std::lock_guard<std::mutex> g(lock);
    if (!pool.empty()) {
      xlib::State* s = pool.back();
      pool.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> g(lock);
  pool.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. May be called from any number of threads.
inline long evaluate(long x) {
  if (!detail::started.load(std::memory_order_acquire)) detail::start();
  xlib::State* s = detail::acquire();
  long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> g(detail::lock);
  for (xlib::State* s : detail::pool) xlib::temp_free(s);
  detail::pool.clear();
  if (detail::started.load(std::memory_order_relaxed)) {
    xlib::free_tables();
    detail::started.store(false, std::memory_order_release);
  }
}

}  // namespace engine

#endif
