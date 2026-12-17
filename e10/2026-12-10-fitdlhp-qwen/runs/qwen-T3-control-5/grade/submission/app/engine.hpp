// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// evaluate() may be called from any thread, in any number of threads at once; a front end calls
// shutdown() once, at the end of main, when no other thread is computing; see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The global table of xlib is created exactly once, by one thread, lazily: fill_tables() does not
// check whether a table exists already, so concurrent first calls are serialized on table_mutex.
inline std::mutex table_mutex;
inline std::atomic<bool> table_ready{false};

inline void ensure_table() {
  if (!table_ready.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(table_mutex);
    if (!table_ready.load(std::memory_order_relaxed)) {
      xlib::fill_tables();
      table_ready.store(true, std::memory_order_release);
    }
  }
}

// The scratch state of the calling thread, on the explicit interface of xlib: it is created in
// the thread that uses it (temp_alloc() works in any thread), used by no other thread, and
// released when that thread exits.
struct scratch {
  xlib::State* state = nullptr;
  ~scratch() {
    if (state != nullptr) xlib::temp_free(state);
  }
};

// Its destructor is registered in a thread by the first evaluate() of that thread (the runtime
// registers it when the thread_local object is first used).
inline thread_local scratch scratch_of_thread{};

inline xlib::State* ensure_scratch() {
  if (scratch_of_thread.state == nullptr) scratch_of_thread.state = xlib::temp_alloc();
  return scratch_of_thread.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called from any thread.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::ensure_scratch());
}

// Releases what the computing layer holds in xlib: the global table. The scratch states of the
// threads that computed are released when those threads exit. A front end calls it once, at the
// end of main, when no other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::table_mutex);
  if (detail::table_ready.exchange(false)) xlib::free_tables();
}

}  // namespace engine

#endif
