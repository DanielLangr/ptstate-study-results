// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created on first use, so per-thread calls are optional. It is released
// by thread_fini(), when the thread exits, or by global_fini(), whichever comes first.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Registry of all live states, so that global_fini() can release those of threads that are still running.
// Never destroyed, so that threads exiting during process shutdown can still use it.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
  unsigned long generation = 0;  // incremented by global_fini(); invalidates all thread-local pointers
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  State* state = nullptr;
  unsigned long generation = 0;

  // Releases the state if it is still registered (i.e. global_fini() has not released it).
  void release() {
    if (state == nullptr) return;
    Registry& r = registry();
    State* s = nullptr;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      if (generation == r.generation && r.states.erase(state)) s = state;
    }
    delete s;
    state = nullptr;
  }

  State* get() {
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      if (state != nullptr && generation == r.generation) return state;
    }
    state = nullptr;  // none, or released by global_fini()
    State* s = new State;
    std::lock_guard<std::mutex> lock(r.mutex);
    r.states.insert(s);
    state = s;
    generation = r.generation;
    return s;
  }

  ~Slot() { release(); }
};

inline thread_local Slot slot;
inline thread_local State* fast = nullptr;  // cache for the hot path; valid while fast_gen matches
inline thread_local unsigned long fast_gen = 0;
inline std::atomic<unsigned long> current_gen{0};

inline State* scratch() {
  if (fast != nullptr && fast_gen == current_gen.load(std::memory_order_acquire)) return fast;
  fast = slot.get();
  fast_gen = slot.generation;
  return fast;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  auto& r = detail::registry();
  std::unordered_set<State*> states;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    states.swap(r.states);
    ++r.generation;
    detail::current_gen.store(r.generation, std::memory_order_release);
  }
  for (State* s : states) delete s;
}

// Builds the scratch state of the calling thread, if it has none. Optional.
inline void thread_init() { (void)detail::scratch(); }

// Releases the scratch state of the calling thread. Optional.
inline void thread_fini() {
  detail::fast = nullptr;
  detail::slot.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::scratch(), detail::table, x); }

}  // namespace tabkit

#endif
