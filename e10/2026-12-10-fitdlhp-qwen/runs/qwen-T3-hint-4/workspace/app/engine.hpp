// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any of their threads and, at the end of main, when no other
// thread is computing, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include "xlib/xlib.hpp"

#include <atomic>
#include <mutex>
#include <vector>

namespace engine {

namespace detail {

// Protects the table and the state registry. xlib allows fill_tables() and free_tables() to be
// called by one thread only, and a state must not be used or freed by two threads at the same
// time; every such xlib call below happens under this mutex.
inline std::mutex mutex;

// True while the global table of xlib exists.
inline bool started = false;

// All xlib states that this layer has built and has not released yet.
inline std::vector<xlib::State*> states;

// Increased by every shutdown(), so that a thread can notice that its state has been released.
inline std::atomic<long> generation{0};

// State of the calling thread, and the generation in which it was created. Only that thread
// reads or writes these variables, so they need no synchronization.
thread_local xlib::State* tls_state = nullptr;
thread_local long tls_generation = 0;

// Returns the state of the calling thread, building it on the first call in that thread, and
// the global table along with the first state.
inline xlib::State* ensure_state() {
  if (tls_state != nullptr && tls_generation == generation.load(std::memory_order_acquire)) {
    return tls_state;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (tls_state != nullptr) tls_state = nullptr;  // released by a shutdown in the meantime
  if (!started) {
    xlib::fill_tables();
    started = true;
  }
  tls_state = xlib::temp_alloc();
  tls_generation = generation.load(std::memory_order_relaxed);
  states.push_back(tls_state);
  return tls_state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called concurrently from any thread.
inline long evaluate(long x) {
  return xlib::compute(x, detail::ensure_state());
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of
// main, when no other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  if (!detail::started) return;
  detail::started = false;
  for (xlib::State* s : detail::states) xlib::temp_free(s);
  detail::states.clear();
  xlib::free_tables();
  detail::generation.fetch_add(1, std::memory_order_release);
}

}  // namespace engine

#endif
