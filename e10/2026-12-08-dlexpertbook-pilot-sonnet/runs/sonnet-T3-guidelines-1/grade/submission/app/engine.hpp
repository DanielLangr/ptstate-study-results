// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// xlib's explicit-state interface is used: states are owned by this layer only. A thread holds a state
// between host_thread_begin() and host_thread_end() (or its exit); at the end the state goes back to a pool
// of idle states, from which the next thread or task takes it, so states are reused across tasks and
// nothing depends on a thread-exit hook. The single table is built under the same lock when a state is
// needed and none exists, and released with the pooled states in host_main_end().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {
namespace detail {

struct Shared {  // never destroyed
  std::mutex m;
  std::vector<xlib::State*> idle;
  bool table_ready = false;
};

inline Shared& shared() {
  static Shared* s = new Shared;
  return *s;
}

inline xlib::State* take() {
  Shared& s = shared();
  std::lock_guard<std::mutex> lock(s.m);
  if (!s.table_ready) {
    xlib::fill_tables();
    s.table_ready = true;
  }
  if (!s.idle.empty()) {
    xlib::State* st = s.idle.back();
    s.idle.pop_back();
    return st;
  }
  return xlib::temp_alloc();
}

inline void give_back(xlib::State* st) {
  Shared& s = shared();
  std::lock_guard<std::mutex> lock(s.m);
  s.idle.push_back(st);
}

// Backup only: returns the state to the pool if the thread ends without host_thread_end().
struct Slot {
  xlib::State* state = nullptr;
  ~Slot() {
    if (state) give_back(state);
  }
};

inline Slot& slot() {
  static thread_local Slot s;
  return s;
}

inline xlib::State* acquire() {
  Slot& s = slot();
  if (!s.state) s.state = take();
  return s.state;
}

inline void release() {
  Slot& s = slot();
  if (s.state) {
    give_back(s.state);
    s.state = nullptr;
  }
}

}  // namespace detail

inline void host_thread_begin() { detail::acquire(); }

inline void host_thread_end() { detail::release(); }

// Releases all idle states and the table; the layer can be used again afterwards.
inline void host_main_end() {
  detail::release();
  detail::Shared& s = detail::shared();
  std::lock_guard<std::mutex> lock(s.m);
  for (xlib::State* st : s.idle) xlib::temp_free(st);
  s.idle.clear();
  if (s.table_ready) {
    xlib::free_tables();
    s.table_ready = false;
  }
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) { return xlib::compute(x, detail::acquire()); }

}  // namespace engine

#endif
