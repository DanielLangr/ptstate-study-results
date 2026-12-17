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
inline std::atomic<Table*> table{nullptr};

// All live states, so that global_fini() can release those of threads that are still running (pool threads
// that outlive the work). Never destroyed: threads may exit after static destruction has begun.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
  unsigned long epoch = 0;  // incremented by global_fini(); invalidates the states released by it
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The state of the calling thread. It is created on demand and released by thread_fini(), at thread exit, or
// by global_fini(), whichever comes first.
struct Slot {
  State* state = nullptr;
  unsigned long epoch = 0;

  void release() {
    if (state == nullptr) return;
    Registry& r = registry();
    State* s = nullptr;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      if (epoch == r.epoch && r.states.erase(state) != 0) s = state;  // else global_fini() freed it already
    }
    delete s;
    state = nullptr;
  }
  State* get() {
    Registry& r = registry();
    if (state != nullptr) {
      std::lock_guard<std::mutex> lock(r.mutex);
      if (epoch == r.epoch) return state;
      state = nullptr;  // released by global_fini()
    }
    State* s = new State;
    std::lock_guard<std::mutex> lock(r.mutex);
    r.states.insert(s);
    state = s;
    epoch = r.epoch;
    return s;
  }
  ~Slot() { release(); }
};
inline thread_local Slot slot;
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the states of all threads. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::unordered_set<State*> states;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    states.swap(r.states);
    ++r.epoch;
  }
  for (State* s : states) delete s;
}

// Optional: the state of the calling thread is created on demand. Does nothing if it exists already.
inline void thread_init() { detail::slot.get(); }

// Optional: releases the state of the calling thread (also done at thread exit and by global_fini()).
inline void thread_fini() { detail::slot.release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::slot.get(), detail::table, x); }

}  // namespace tabkit

#endif
