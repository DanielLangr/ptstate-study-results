// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() (concurrently, from any of their threads) and, at the end of main,
// shutdown() once, when no other thread is computing; see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// True while a table of xlib exists, i.e. between the first evaluate() and shutdown().
inline std::atomic<bool> started{false};

// Guards the creation of the table and of a thread's state, so that at most one
// thread builds each of them.
inline std::mutex guard;

// The xlib state of the calling thread, built and released with the explicit
// interface of xlib (xlib::temp_alloc/xlib::temp_free). Each thread that computes
// builds its own state, once, on its first evaluate(); a state is never shared,
// and the destructor of this object releases it when the thread ends, so no
// state is left behind by threads that a front end does not finalize.
struct ThreadState {
  xlib::State* state = nullptr;
  ~ThreadState() {
    if (state != nullptr) {
      xlib::temp_free(state);
      state = nullptr;
    }
  }
};
inline thread_local ThreadState this_thread;

// Makes sure that a table of xlib exists, building it on the first call.
inline void start() {
  if (started.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(guard);
  if (!started.load(std::memory_order_relaxed)) {
    xlib::fill_tables();  // at most one table may exist; built by one thread only
    started.store(true, std::memory_order_release);
  }
}

// The state of the calling thread, built on first use.
inline xlib::State* state() {
  if (this_thread.state == nullptr) {
    std::lock_guard<std::mutex> lock(guard);
    if (this_thread.state == nullptr) this_thread.state = xlib::temp_alloc();
  }
  return this_thread.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Concurrent calls from several threads are
// allowed: the table is built once, on the first call, and each thread computes
// with its own state.
inline long evaluate(long x) {
  detail::start();
  return xlib::compute(x, detail::state());
}

// Releases what the computing layer holds in xlib: the table, and the state of
// the calling thread. The states of the other threads are released by the
// destructor of detail::this_thread when those threads end. A front end calls
// it once, at the end of main, when no other thread is computing.
inline void shutdown() {
  if (!detail::started.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(detail::guard);
  if (detail::started.load(std::memory_order_relaxed)) {
    if (detail::this_thread.state != nullptr) {  // the state of the calling thread
      xlib::temp_free(detail::this_thread.state);
      detail::this_thread.state = nullptr;
    }
    xlib::free_tables();
    detail::started.store(false, std::memory_order_release);
  }
}

}  // namespace engine

#endif
