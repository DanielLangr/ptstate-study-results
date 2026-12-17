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

// All live states, so that global_fini() can release those of threads that are still running. The registry
// is never destroyed: threads may exit after static destruction has begun.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
  std::atomic<unsigned long> generation{0};  // bumped when global_fini() releases the states
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The state of the calling thread, created on first use. It is released by thread_fini() (when the
// thread_init() calls are balanced), when the thread exits, or by global_fini(), whichever comes first.
struct Slot {
  State* state = nullptr;
  unsigned long generation = 0;
  long refs = 0;  // thread_init() calls not yet matched by thread_fini()

  // Forgets a state that global_fini() has released already.
  void validate() {
    if (state != nullptr && generation != registry().generation.load()) {
      state = nullptr;
      refs = 0;
    }
  }

  State* get() {
    validate();
    if (state == nullptr) {
      State* s = new State;
      Registry& r = registry();
      std::lock_guard<std::mutex> lock(r.mutex);
      r.states.insert(s);
      state = s;
      generation = r.generation.load();
    }
    return state;
  }

  void release() {
    validate();
    if (state == nullptr) return;
    State* s = state;
    state = nullptr;
    refs = 0;
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      r.states.erase(s);
    }
    delete s;
  }

  ~Slot() { release(); }
};

inline Slot& slot() {
  static thread_local Slot s;
  return s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the states of all threads. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  r.generation.fetch_add(1);
  for (State* s : r.states) delete s;
  r.states.clear();
}

// Optional: the state of a thread is created on demand. Calls may be nested; the state is released by the
// thread_fini() that matches the outermost thread_init().
inline void thread_init() {
  detail::Slot& s = detail::slot();
  s.get();
  ++s.refs;
}

// Optional: releases the state of the calling thread when the calls are balanced.
inline void thread_fini() {
  detail::Slot& s = detail::slot();
  s.validate();
  if (s.state == nullptr) return;
  if (s.refs > 1) {
    --s.refs;
    return;
  }
  s.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  Table* t = detail::table;
  return detail::compute_with(t != nullptr ? detail::slot().get() : nullptr, t, x);
}

}  // namespace tabkit

#endif
