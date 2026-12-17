// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// Safe to use from several threads:
//   - The xlib global table is filled exactly once, by the thread that first calls evaluate();
//     it exists for every computation and is released by shutdown().
//   - Every thread that computes allocates its own xlib scratch state (xlib's explicit interface,
//     temp_alloc/temp_free), so no state is ever used by two threads at once. Each state is
//     released automatically when its thread exits, so a front end never has to clean up threads
//     it does not control.
//   - shutdown() is called once, at the end of main, when no other thread is computing: it releases
//     the calling thread's state (the other threads' states were already released as those threads
//     exited) and the global table.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>  // std::once_flag, std::call_once

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The global xlib table is filled exactly once, by the thread that wins the first evaluate() call.
// std::call_once guarantees fill_tables() runs a single time and that no computation proceeds until
// it has finished, which is what xlib requires (one thread fills it; it must exist during every
// computation; at most one at a time).
inline std::once_flag table_flag;

// Owns the calling thread's xlib scratch state. The state is never shared between threads and is
// released here when the owning thread exits (or earlier, by shutdown(), which nulls the pointer so
// this destructor does not release it a second time).
struct StateHolder {
  xlib::State* s = nullptr;
  StateHolder() = default;
  ~StateHolder() {
    if (s) {
      xlib::temp_free(s);
      s = nullptr;
    }
  }
  StateHolder(const StateHolder&) = delete;
  StateHolder& operator=(const StateHolder&) = delete;
  StateHolder(StateHolder&&) = delete;
  StateHolder& operator=(StateHolder&&) = delete;
};
inline thread_local StateHolder tls_state;

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called from any thread, at any time, any number of times;
// the first call (from whatever thread it is) prepares the xlib table.
inline long evaluate(long x) {
  std::call_once(detail::table_flag, [] { xlib::fill_tables(); });
  xlib::State* s = detail::tls_state.s;
  if (s == nullptr) {
    s = xlib::temp_alloc();
    detail::tls_state.s = s;
  }
  return xlib::compute(x, s);
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main,
// when no other thread is computing: it releases the calling thread's scratch state and the global
// table. States of the other computing threads were already released as those threads exited.
inline void shutdown() {
  if (detail::tls_state.s) {
    xlib::temp_free(detail::tls_state.s);
    detail::tls_state.s = nullptr;
  }
  xlib::free_tables();
}

}  // namespace engine

#endif
