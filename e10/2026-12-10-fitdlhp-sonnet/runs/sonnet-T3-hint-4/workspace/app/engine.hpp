// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called concurrently from threads created by any threading API. It does not rely on
// per-thread state (no thread_local, no thread exit hooks): each call borrows an explicit xlib state from a
// pool and returns it afterwards, so the number of states is bounded by the peak concurrency, and
// shutdown() can release every state.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::atomic<bool> started{false};
inline std::mutex mutex;                    // guards everything below and table setup/teardown
inline std::vector<xlib::State*> all;       // every state that exists
inline std::vector<xlib::State*> idle;      // states not in use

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
    if (!idle.empty()) {
      xlib::State* s = idle.back();
      idle.pop_back();
      return s;
    }
  }
  xlib::State* s = xlib::temp_alloc();  // expensive: outside the lock
  std::lock_guard<std::mutex> lock(mutex);
  all.push_back(s);
  return s;
}

inline void release(xlib::State* s) {
  std::lock_guard<std::mutex> lock(mutex);
  idle.push_back(s);
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Safe to call from any thread.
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
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::all) xlib::temp_free(s);
  detail::all.clear();
  detail::idle.clear();
  if (detail::started.load(std::memory_order_relaxed)) {
    xlib::free_tables();
    detail::started.store(false, std::memory_order_release);
  }
}

}  // namespace engine

#endif
