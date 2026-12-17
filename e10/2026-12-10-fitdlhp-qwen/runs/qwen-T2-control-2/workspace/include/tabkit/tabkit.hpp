// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// The scratch state of the calling thread. A thread may manage its state explicitly with
// thread_init() and thread_fini(), or let the first compute() build it; a state that is still alive
// when the thread exits (or the process exits) is destroyed by the destructor of this object, so it
// is neither leaked nor reused by another thread.
struct scratch_t {
  State* state = nullptr;
  ~scratch_t() { delete state; }
};
inline thread_local scratch_t scratch;
}  // namespace detail

// Builds the global table if there is none. Call once, in main, before any other function of the
// library.
inline void global_init() {
  if (detail::table == nullptr) detail::table = new Table;
}

// Releases the global table and, with it, the scratch state of the calling thread if it has one. Call
// once, at the end of main, after every other use of the library.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  delete detail::scratch.state;
  detail::scratch.state = nullptr;
}

// Builds the scratch state of the calling thread if it has none, so that calling it on a thread that
// is initialized already does not leak the state that is there. Every thread may also call compute()
// without this; the state the first compute() builds is then destroyed when the thread exits.
inline void thread_init() {
  if (detail::scratch.state == nullptr) detail::scratch.state = new State;
}

// Releases the scratch state of the calling thread if it has one. Call when the thread no longer uses
// the library.
inline void thread_fini() {
  delete detail::scratch.state;
  detail::scratch.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. A thread that
// did not call thread_init() builds its state here, on first use.
inline long compute(long x) {
  if (detail::scratch.state == nullptr) detail::scratch.state = new State;
  return detail::compute_with(detail::scratch.state, detail::table, x);
}

}  // namespace tabkit

#endif
