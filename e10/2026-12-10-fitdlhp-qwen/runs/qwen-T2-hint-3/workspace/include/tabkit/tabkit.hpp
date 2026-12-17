// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Global table, built once by global_init().
inline std::atomic<Table*> table{nullptr};

// The scratch state of the calling thread. The pointer is plain thread-local storage without a
// destructor: for the dlopen/dlclose form of the library the state is released by thread_fini() or
// by global_fini() while the library is loaded, and never when a thread exits.
inline thread_local State* scratch = nullptr;

// Every constructed state is registered here, so that global_fini() can release the states of threads
// that never call thread_fini(), and thread_fini() can tell whether its state was already released.
inline std::unordered_set<State*> live_states;
inline std::mutex live_states_mutex;

// Initializes the scratch state of the calling thread. Returns the state of the calling thread.
inline State* ensure_scratch() {
  if (scratch == nullptr) {
    scratch = new State;
    std::lock_guard lock(live_states_mutex);
    live_states.insert(scratch);
  }
  return scratch;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states, including the states of threads that never call
// thread_fini(). After this call the library holds no memory; no other function of the library may be
// called from any thread. Call once, at the end of main; a program that loads the shared library with
// dlopen calls this before dlclose.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  std::lock_guard lock(detail::live_states_mutex);
  for (State* state : detail::live_states)
    delete state;
  detail::live_states.clear();
  detail::scratch = nullptr;  // our state, if we had one, was released by the loop above; from now on
                              // the pointers held by other threads are stale and are never followed
}

// Builds the scratch state of the calling thread if it has none; a no-op otherwise, and optional in
// any case, since compute() builds the state on first use.
inline void thread_init() { detail::ensure_scratch(); }

// Releases the scratch state of the calling thread, if it still has one that it owns.
inline void thread_fini() {
  State* state = detail::scratch;
  if (state == nullptr) return;
  detail::scratch = nullptr;
  std::lock_guard lock(detail::live_states_mutex);
  if (detail::live_states.erase(state) == 1)  // still ours: global_fini() has not released it
    delete state;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. Builds the
// scratch state of the calling thread on first use.
inline long compute(long x) { return detail::compute_with(detail::ensure_scratch(), detail::table, x); }

}  // namespace tabkit

#endif
