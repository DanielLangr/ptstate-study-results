// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Every thread that uses the library has at most one scratch state. A state is created on the first
// thread_init() or compute() of the thread, kept for the life of the thread, and destroyed when the
// thread's balanced thread_init()/thread_fini() calls run out (thread_fini with no live
// thread_init() before it) or when the thread ends. A program that never calls thread_init() and
// thread_fini() works as well: it calls global_init() in main, compute() wherever it computes, and
// global_fini() at the end of main.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// The scratch state of one thread and the balance of its thread_init()/thread_fini() calls.
struct Slot {
  State* state = nullptr;
  long inits = 0;  // thread_init() calls of this thread not yet balanced by thread_fini()

  // Destroys a state the thread left behind: it ended without a final thread_fini().
  ~Slot() {
    delete state;
    state = nullptr;
  }
};
inline thread_local Slot slot;

inline State* acquire(State*& s) {
  if (s == nullptr) s = new State;
  return s;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  if (detail::table.load(std::memory_order_acquire) == nullptr) detail::table = new Table;
}

// Releases the global table. Call once, at the end of main.
inline void global_fini() { delete detail::table.exchange(nullptr); }

// Marks the calling thread as using the library and builds its scratch state if it does not exist yet.
// A thread that is already initialized keeps its state: calling this again is a no-op for the state.
inline void thread_init() {
  ++detail::slot.inits;
  detail::acquire(detail::slot.state);
}

// Releases the scratch state of the calling thread. Call when the thread no longer uses the library.
inline void thread_fini() {
  if (detail::slot.inits > 0) --detail::slot.inits;
  if (detail::slot.inits == 0 && detail::slot.state != nullptr) {
    delete detail::slot.state;
    detail::slot.state = nullptr;
  }
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  const Table* t = detail::table.load(std::memory_order_acquire);
  State* s = detail::slot.state;
  if (s == nullptr && t != nullptr) s = detail::acquire(detail::slot.state);
  return detail::compute_with(s, t, x);
}

}  // namespace tabkit

#endif
