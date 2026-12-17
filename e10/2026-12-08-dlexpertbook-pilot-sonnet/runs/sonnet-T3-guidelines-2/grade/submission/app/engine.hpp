// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// Only the explicit-state interface of xlib is used. States live in a pool under a mutex; a thread holds
// one between host_thread_begin() and host_thread_end() and returns it there, so nothing depends on
// thread exit. evaluate() outside such a span borrows a state for the one call. The table is built
// together with the first state and released, with all pooled states, by host_main_end().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {
namespace detail {

struct Pool {  // never destroyed
  std::mutex m;
  std::vector<xlib::State*> free_states;
  long outstanding = 0;  // states handed out and not yet returned
  bool table = false;
};

inline Pool& pool() {
  static Pool* p = new Pool;
  return *p;
}

struct Slot {  // trivial type, constant initialization
  xlib::State* state;
  int depth;
};
inline thread_local Slot slot = {nullptr, 0};

inline xlib::State* acquire() {
  Pool& p = pool();
  std::lock_guard<std::mutex> lock(p.m);
  if (!p.table) {
    xlib::fill_tables();
    p.table = true;
  }
  ++p.outstanding;
  if (p.free_states.empty()) return xlib::temp_alloc();
  xlib::State* s = p.free_states.back();
  p.free_states.pop_back();
  return s;
}

inline void release(xlib::State* s) {
  Pool& p = pool();
  std::lock_guard<std::mutex> lock(p.m);
  --p.outstanding;
  p.free_states.push_back(s);
}

}  // namespace detail

inline void host_thread_begin() {
  detail::Slot& s = detail::slot;
  if (s.depth++ == 0) s.state = detail::acquire();
}

inline void host_thread_end() {
  detail::Slot& s = detail::slot;
  if (s.depth == 0) return;
  if (--s.depth == 0) {
    detail::release(s.state);
    s.state = nullptr;
  }
}

// Releases all pooled states and the table. No other thread may be inside the computing layer.
inline void host_main_end() {
  detail::Pool& p = detail::pool();
  std::lock_guard<std::mutex> lock(p.m);
  for (xlib::State* s : p.free_states) xlib::temp_free(s);
  p.free_states.clear();
  if (p.outstanding == 0 && p.table) {
    xlib::free_tables();
    p.table = false;
  }
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  if (detail::slot.state != nullptr) return xlib::compute(x, detail::slot.state);
  xlib::State* s = detail::acquire();
  long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

}  // namespace engine

#endif
