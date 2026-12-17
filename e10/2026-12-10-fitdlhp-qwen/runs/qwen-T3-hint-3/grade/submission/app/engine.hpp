// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any of their threads and, at the end of main, shutdown();
// see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The xlib table: built by the first evaluate() call, released by shutdown(). At most one table
// exists at any time, as xlib requires. table_mutex serializes the building and the releasing;
// table_ready is checked without the lock on the common path.
inline std::mutex table_mutex;
inline std::atomic<bool> table_ready{false};

// The xlib state of the calling thread: built on the first evaluate() call in the thread, released
// when the thread ends. Each state is used by one thread only, as xlib requires.
struct per_thread {
  xlib::State* state = nullptr;
  per_thread() = default;
  ~per_thread() {
    if (state != nullptr) xlib::temp_free(state);
  }
  per_thread(const per_thread&) = delete;
  per_thread& operator=(const per_thread&) = delete;
};
inline thread_local per_thread tls;

// Builds the xlib table if it does not exist yet.
inline void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(table_mutex);
  if (!table_ready.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_ready.store(true, std::memory_order_release);
  }
}

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called at once by any number of threads.
inline long evaluate(long x) {
  detail::ensure_table();
  if (detail::tls.state == nullptr) detail::tls.state = xlib::temp_alloc();
  return xlib::compute(x, detail::tls.state);
}

// Releases what the computing layer holds in xlib: the table and the state of the calling thread.
// The state of a thread that has ended is released by that thread. A front end calls shutdown()
// once, at the end of main, when no other thread is computing.
inline void shutdown() {
  if (detail::tls.state != nullptr) {
    xlib::temp_free(detail::tls.state);
    detail::tls.state = nullptr;
  }
  if (detail::table_ready.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(detail::table_mutex);
    if (detail::table_ready.load(std::memory_order_relaxed)) {
      detail::table_ready.store(false, std::memory_order_relaxed);
      xlib::free_tables();
    }
  }
}

}  // namespace engine

#endif
