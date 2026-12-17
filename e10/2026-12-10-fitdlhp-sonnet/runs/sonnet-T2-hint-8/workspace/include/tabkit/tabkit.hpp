// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Scratch states are created lazily by compute() in whichever thread calls it, so per-thread calls are
// optional. thread_init() and thread_fini() remain valid and are idempotent. Every state is also
// registered, so that it is released when its thread exits (whatever API created the thread) or, at the
// latest, by global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// Registry of live states. Heap-allocated and never destroyed, so that it outlives thread-exit
// destructors that run late.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
  unsigned long epoch = 0;  // incremented by global_fini(); invalidates states held by threads
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The state of one thread. Its destructor releases the state when the thread exits.
struct Slot {
  State* state = nullptr;
  unsigned long epoch = 0;

  // The state, if it is still alive (not released by global_fini()).
  State* current() {
    if (state != nullptr) {
      Registry& r = registry();
      std::lock_guard<std::mutex> g(r.mutex);
      if (epoch == r.epoch) return state;
      state = nullptr;
    }
    return nullptr;
  }

  State* get() {
    if (state != nullptr && current() != nullptr) return state;
    State* s = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> g(r.mutex);
    r.states.insert(s);
    state = s;
    epoch = r.epoch;
    return s;
  }

  void release() {
    if (state == nullptr) return;
    Registry& r = registry();
    State* s = nullptr;
    {
      std::lock_guard<std::mutex> g(r.mutex);
      if (epoch == r.epoch && r.states.erase(state) != 0) s = state;
      state = nullptr;
    }
    delete s;
  }

  ~Slot() { release(); }
};
inline thread_local Slot slot;
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all remaining states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::unordered_set<State*> doomed;
  {
    std::lock_guard<std::mutex> g(r.mutex);
    doomed.swap(r.states);
    ++r.epoch;
  }
  for (State* s : doomed) delete s;
}

// Builds the scratch state of the calling thread if it has none. Optional.
inline void thread_init() { detail::slot.get(); }

// Releases the scratch state of the calling thread, if any. Optional.
inline void thread_fini() { detail::slot.release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::slot.get(), detail::table, x); }

}  // namespace tabkit

#endif
