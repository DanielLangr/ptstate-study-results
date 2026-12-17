// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Scratch states are created lazily by compute() in the calling thread, so threads need no per-thread
// calls. thread_init() and thread_fini() remain as optional hints: thread_init() is idempotent, and
// thread_fini() releases the state early. All states are registered, so that they are released when their
// thread ends or, at the latest, in global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Owner of all live states. Never destroyed, so that threads ending after static destruction are safe.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
  unsigned long generation = 0;  // incremented by global_fini(); invalidates all thread slots
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  State* state = nullptr;
  unsigned long generation = 0;

  void release() {
    if (!state) return;
    State* s = state;
    state = nullptr;
    Registry& r = registry();
    bool owned;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      owned = generation == r.generation && r.states.erase(s) == 1;
    }
    if (owned) delete s;
  }
  ~Slot() { release(); }
};

inline thread_local Slot slot;

inline State* current() {
  Slot& s = slot;
  if (s.state) {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (s.generation == r.generation) return s.state;
    s.state = nullptr;  // already deleted by global_fini()
  }
  State* n = new State;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  r.states.insert(n);
  s.state = n;
  s.generation = r.generation;
  return n;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  Table* t = new Table;
  delete detail::table.exchange(t);
}

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::unordered_set<State*> states;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    states.swap(r.states);
    ++r.generation;
  }
  for (State* s : states) delete s;
}

// Optional: builds the scratch state of the calling thread if it has none.
inline void thread_init() { detail::current(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() { detail::slot.release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  Table* t = detail::table.load();
  return detail::compute_with(t ? detail::current() : nullptr, t, x);
}

}  // namespace tabkit

#endif
