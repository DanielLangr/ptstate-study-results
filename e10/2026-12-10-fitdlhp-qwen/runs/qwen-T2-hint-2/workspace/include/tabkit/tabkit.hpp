// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The library can be used two ways:
//   * with per-thread calls: a program calls thread_init() before and thread_fini() after its first and
//     last compute() in each thread. Calling thread_init() on a thread that is initialized already is a
//     no-op, so it is safe to call it at the start and thread_fini() at the end of every thread of every
//     region, including an already-initialized primary thread, without leaking memory.
//   * without per-thread calls: a program calls global_init() and global_fini() once and compute() from
//     any thread, and nothing else. The scratch state of a thread is then built on its first compute() and
//     released when the thread ends (or when global_fini() runs on it), so no per-thread bookkeeping is
//     needed by the program.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// The scratch state of the calling thread. A thread-local object that owns its state and releases it in its
// destructor, so a state is released automatically when its thread ends. A thread that calls thread_fini()
// (or global_fini()) releases it early; the destructor then finds nothing to release.
struct Scratch {
  State* s = nullptr;
  ~Scratch() { delete s; }
  Scratch() = default;
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

// The scratch state of the calling thread. The function-local thread_local is built the first time it is
// needed in a thread and released when that thread ends, which is what reclaims the state of a thread that
// never calls thread_fini().
inline Scratch& scratch() {
  static thread_local Scratch x;
  return x;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library. A repeated call
// leaves the existing table in place rather than building a second one.
inline void global_init() {
  if (detail::table.load(std::memory_order_acquire) == nullptr) detail::table = new Table;
}

// Releases the global table, and the scratch state of the calling thread (usually the main thread), so that
// a program without per-thread calls leaves no state of its own behind. Other threads release their states
// when they end. Call once, at the end of main.
inline void global_fini() {
  delete detail::scratch().s;
  detail::scratch().s = nullptr;
  delete detail::table.exchange(nullptr);
}

// Builds the scratch state of the calling thread. Every thread that calls compute() must have a state; this
// creates one. It is a no-op on a thread that is initialized already, so it is safe to call it again, for
// example at the start of every parallel region.
inline void thread_init() {
  if (detail::scratch().s == nullptr) detail::scratch().s = new State;
}

// Releases the scratch state of the calling thread. A no-op on a thread that is not initialized. Call when
// the thread no longer uses the library.
inline void thread_fini() {
  delete detail::scratch().s;
  detail::scratch().s = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. The scratch state
// of the calling thread is built on first use, so compute() also works on a thread that never called
// thread_init().
inline long compute(long x) {
  if (detail::scratch().s == nullptr) detail::scratch().s = new State;
  return detail::compute_with(detail::scratch().s, detail::table.load(std::memory_order_acquire), x);
}

}  // namespace tabkit

#endif
