// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// A program may use the library in two ways, and both work:
//   * with per-thread calls: global_init(), thread_init() / thread_fini() around each thread's use, then
//     global_fini(); and
//   * without per-thread calls: global_init(), compute() from any thread, global_fini().
// The second form is for programs that are not built around OpenMP parallel regions (thread pools,
// task-based libraries) and have no place for the per-thread calls.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};
inline thread_local State* scratch = nullptr;

// Registry of every live State, so that global_fini() can reclaim the states of threads that ended
// without calling thread_fini() (or never called it). Only touched while creating or releasing a state,
// never on the compute() fast path once the thread's state exists.
inline std::mutex registry_mutex;
inline std::vector<State*> registry;

// Returns the State of the calling thread, creating and registering it on first use. Idempotent: a
// thread that already has a State keeps it, so calling this repeatedly (e.g. thread_init() on a thread
// that is initialized already) never leaks the previous state.
inline State* state() {
  if (scratch != nullptr) return scratch;
  State* s = new State;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    registry.push_back(s);
  }
  scratch = s;
  return s;
}

// Releases s if it is still registered; a State that was already reclaimed (e.g. by global_fini()) is
// not deleted twice.
inline void release(State* s) {
  if (s == nullptr) return;
  bool ours;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto it = std::find(registry.begin(), registry.end(), s);
    ours = (it != registry.end());
    if (ours) registry.erase(it);
  }
  if (ours) delete s;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and reclaims the states of all threads. Call once, at the end of main. A
// program that loaded the shared library with dlopen calls this before dlclose.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  std::vector<State*> rest;
  {
    std::lock_guard<std::mutex> lock(detail::registry_mutex);
    rest.swap(detail::registry);
  }
  for (State* s : rest) delete s;
}

// Builds the scratch state of the calling thread if it does not exist yet. Safe to call when the thread
// is initialized already: the existing state is kept.
inline void thread_init() { detail::state(); }

// Releases the scratch state of the calling thread. Call when the thread no longer uses the library.
inline void thread_fini() {
  State* s = detail::scratch;
  detail::scratch = nullptr;
  detail::release(s);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. Creates the
// thread's state on first use, so a thread may call this without a prior thread_init().
inline long compute(long x) { return detail::compute_with(detail::state(), detail::table, x); }

}  // namespace tabkit

#endif
