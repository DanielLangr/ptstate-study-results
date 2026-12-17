// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is managed by the library: it is built on first use (by thread_init() or
// by compute()) and released when the thread no longer uses it (by the last thread_fini() of the thread,
// by global_fini() in the calling thread, or when the thread ends). Programs therefore may either use the
// per-thread calls in every thread that computes, or only the global calls, in which case the state of
// every thread that calls compute() is built and released automatically.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// The scratch state of the calling thread and its bookkeeping:
//  - state: the thread's state, or nullptr if the thread has none;
//  - refs: the number of thread_init() calls of the thread that have not yet been matched by a
//    thread_fini() call.
// While refs is greater than zero the state outlives any pair of per-thread calls, so a thread that is
// initialized and released repeatedly (for instance the primary thread of every OpenMP region, which the
// program re-initializes although it is initialized already) keeps the state it built and does not leak a
// state per call. A state whose refs is zero (built by compute() for a thread that does not use the
// per-thread calls) is released when the thread ends.
struct ThreadData {
  State* state = nullptr;
  long refs = 0;
  ~ThreadData() { delete state; }
};
inline thread_local ThreadData data;

// Makes the calling thread have a scratch state, building it if it has none yet.
inline State* ensure_state() {
  if (data.state == nullptr) data.state = new State;
  return data.state;
}

// Releases the scratch state of the calling thread, if it has one.
inline void drop_state() {
  delete data.state;
  data.state = nullptr;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and, if the calling thread has a scratch state, that state. Call once, at the
// end of main, after the threads of the program have finished using the library.
inline void global_fini() {
  detail::drop_state();
  detail::data.refs = 0;
  delete detail::table.exchange(nullptr);
}

// Makes the calling thread have a scratch state, building it if it has none, and records one use of the
// state by the thread. Calls from a thread that has a state already keep it in place.
inline void thread_init() {
  detail::ensure_state();
  ++detail::data.refs;
}

// Releases one use of the scratch state of the calling thread and, when the last use is released, the
// state itself. A call from a thread that has no use recorded does nothing.
inline void thread_fini() {
  if (detail::data.refs > 0) {
    --detail::data.refs;
    if (detail::data.refs == 0) detail::drop_state();
  }
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. A thread that
// has no scratch state gets one built on demand, so the per-thread calls are optional.
inline long compute(long x) {
  return detail::compute_with(detail::ensure_state(), detail::table, x);
}

}  // namespace tabkit

#endif
