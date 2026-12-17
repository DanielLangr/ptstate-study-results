// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// The scratch state of one thread, owned by the thread. The state is created when the thread first uses
// the library (or earlier, by an explicit thread_init) and is released by thread_fini or, if the thread
// never calls it, when the thread exits.
struct Scratch {
  State* state = nullptr;
  ~Scratch() {
    delete state;
    state = nullptr;
  }
};
inline thread_local Scratch scratch;

// The scratch state of the calling thread, created on demand.
inline State* ensure_scratch() {
  State* s = scratch.state;
  if (s == nullptr) {
    s = new State;
    scratch.state = s;
  }
  return s;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function.
inline void global_init() { detail::table = new Table; }

// Releases the global table. Call once, at the end of main.
inline void global_fini() { delete detail::table.exchange(nullptr); }

// Makes sure the calling thread has a scratch state, building one if it does not have one yet. Calling
// it on a thread that already has a state keeps the existing state, so calling it once again for the
// same thread (as some OpenMP programs do in every parallel region, the primary thread included) does
// not build a new state or leak the old one.
inline void thread_init() { detail::ensure_scratch(); }

// Releases the scratch state of the calling thread. Call when the thread no longer uses the library;
// if it is never called, the state is released when the thread exits. Calling it on a thread without a
// state, or more than once, is a no-op.
inline void thread_fini() {
  delete detail::scratch.state;
  detail::scratch.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. The state is
// created on demand, so a thread does not need to call thread_init() before its first compute().
inline long compute(long x) { return detail::compute_with(detail::ensure_scratch(), detail::table, x); }

}  // namespace tabkit

#endif
