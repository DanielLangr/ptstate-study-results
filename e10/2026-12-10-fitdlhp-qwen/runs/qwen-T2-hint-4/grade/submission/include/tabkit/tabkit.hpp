// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The global table.
inline std::atomic<Table*> table{nullptr};

// The scratch state of the calling thread. It is built by thread_init() or, lazily, on the thread's
// first compute(), and released by thread_fini() or, when the thread ends without one, by the
// destructor of the storage below. Each thread owns its storage, so no synchronization is needed.
struct Scratch {
  State* s = nullptr;
  Scratch() = default;
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
  ~Scratch() { delete s; }
};
inline thread_local Scratch scratch;

// Returns the scratch state of the calling thread, building it if it does not exist.
inline State& state() {
  if (scratch.s == nullptr) scratch.s = new State;
  return *scratch.s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table. Call once, at the end of main.
inline void global_fini() { delete detail::table.exchange(nullptr); }

// Makes sure the scratch state of the calling thread exists, so that the thread may call compute().
// A thread whose state exists already, for example the primary thread of an OpenMP region whose thread
// is initialized already, is left alone: the call is safe to repeat, and it is not needed at all
// because compute() builds the state lazily.
inline void thread_init() { (void)detail::state(); }

// Releases the scratch state of the calling thread. Call when the thread no longer uses the library;
// the call is safe when no state exists, and a later thread_init() or compute() builds a new state.
inline void thread_fini() {
  delete detail::scratch.s;
  detail::scratch.s = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. A thread that
// has not called thread_init() gets its state built on the first call, so programs that do not know
// about the per-thread calls work as long as they call global_init() and global_fini().
inline long compute(long x) {
  const Table* t = detail::table.load();
  if (t == nullptr) return detail::compute_with(nullptr, nullptr, x);
  return detail::compute_with(&detail::state(), t, x);
}

}  // namespace tabkit

#endif
