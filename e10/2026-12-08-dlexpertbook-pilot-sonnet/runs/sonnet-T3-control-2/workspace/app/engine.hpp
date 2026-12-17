// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// Design: states are built with xlib's explicit-state interface and kept in a global pool, so that no
// xlib thread-local storage is involved and no thread has to exit for its state to be released. A thread
// takes a state from the pool in host_thread_begin() and gives it back in host_thread_end(); the
// per-thread bookkeeping is trivially constructible (safe in threads of any runtime). The single table is
// built on demand under a mutex. host_main_end() releases the pooled states and the table; a static
// destructor does the same if a front end never calls it. A use outside begin/end borrows a state for
// the duration of the call.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {
namespace detail {

struct Shared {
  std::mutex mutex;
  std::vector<xlib::State*> pool;  // idle states
  bool table_built = false;
  std::atomic<bool> table_ready{false};

  void ensure_table_locked() {
    if (!table_built) {
      xlib::fill_tables();
      table_built = true;
      table_ready.store(true, std::memory_order_release);
    }
  }
  void release_all() {
    std::lock_guard<std::mutex> lock(mutex);
    for (xlib::State* s : pool) xlib::temp_free(s);
    pool.clear();
    if (table_built) {
      table_ready.store(false, std::memory_order_release);
      xlib::free_tables();
      table_built = false;
    }
  }
  ~Shared() { release_all(); }
};

inline Shared& shared() {
  static Shared s;
  return s;
}

// Trivially constructible per-thread data.
inline thread_local xlib::State* tl_state = nullptr;
inline thread_local int tl_depth = 0;

inline xlib::State* acquire() {
  Shared& sh = shared();
  std::lock_guard<std::mutex> lock(sh.mutex);
  sh.ensure_table_locked();
  if (!sh.pool.empty()) {
    xlib::State* s = sh.pool.back();
    sh.pool.pop_back();
    return s;
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  Shared& sh = shared();
  std::lock_guard<std::mutex> lock(sh.mutex);
  sh.pool.push_back(s);
}

}  // namespace detail

inline void host_thread_begin() {
  if (detail::tl_depth++ == 0) detail::tl_state = detail::acquire();
}

inline void host_thread_end() {
  if (detail::tl_depth > 0 && --detail::tl_depth == 0) {
    xlib::State* s = detail::tl_state;
    detail::tl_state = nullptr;
    detail::release(s);
  }
}

inline void host_main_end() { detail::shared().release_all(); }

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  if (detail::tl_state != nullptr) return xlib::compute(x, detail::tl_state);
  xlib::State* s = detail::acquire();
  long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

}  // namespace engine

#endif
