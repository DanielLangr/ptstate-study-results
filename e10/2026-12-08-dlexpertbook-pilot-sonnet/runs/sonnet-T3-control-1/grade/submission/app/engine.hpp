// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// The table is built lazily, once, under a lock, and released by host_main_end() or at program end. States
// are built with the explicit interface and kept in a global pool: a thread holds one state while it is
// between host_thread_begin() and host_thread_end() (or, without those calls, until it exits) and returns
// it to the pool afterwards. The pool is emptied by host_main_end() and at program end, so no state is left
// behind even when threads of a runtime are never joined.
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
  std::vector<xlib::State*> pool;  // states not held by any thread
  bool table_built = false;
  std::atomic<bool> table_ready{false};
  bool dead = false;  // static destruction has begun

  void free_table_locked() {
    if (table_built) {
      xlib::free_tables();
      table_built = false;
    }
    table_ready.store(false, std::memory_order_release);
  }
  void free_pool_locked() {
    for (xlib::State* s : pool) xlib::temp_free(s);
    pool.clear();
  }
  ~Shared() {
    std::lock_guard<std::mutex> lock(mutex);
    free_table_locked();
    free_pool_locked();
    dead = true;
  }
};

inline Shared& shared() {
  static Shared s;
  return s;
}

inline void ensure_table() {
  Shared& s = shared();
  if (s.table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(s.mutex);
  if (!s.table_built) {
    xlib::fill_tables();
    s.table_built = true;
  }
  s.table_ready.store(true, std::memory_order_release);
}

struct Holder {
  xlib::State* state = nullptr;

  xlib::State* get() {
    if (state == nullptr) {
      Shared& s = shared();
      {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.pool.empty()) {
          state = s.pool.back();
          s.pool.pop_back();
        }
      }
      if (state == nullptr) state = xlib::temp_alloc();
    }
    return state;
  }
  void release() {
    if (state == nullptr) return;
    Shared& s = shared();
    {
      std::lock_guard<std::mutex> lock(s.mutex);
      if (!s.dead) {
        s.pool.push_back(state);
        state = nullptr;
      }
    }
    if (state != nullptr) {
      xlib::temp_free(state);
      state = nullptr;
    }
  }
  ~Holder() { release(); }
};

inline Holder& holder() {
  thread_local Holder h;
  return h;
}

}  // namespace detail

inline void host_thread_begin() {
  detail::ensure_table();
  detail::holder().get();
}

inline void host_thread_end() { detail::holder().release(); }

inline void host_main_end() {
  detail::Shared& s = detail::shared();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.free_table_locked();
  s.free_pool_locked();
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::holder().get());
}

}  // namespace engine

#endif
