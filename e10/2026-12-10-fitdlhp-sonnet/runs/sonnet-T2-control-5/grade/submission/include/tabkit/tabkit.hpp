// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created on the first compute() of that thread, so threads need no
// per-thread calls. thread_init()/thread_fini() are still accepted: they nest (a thread that is
// initialized already may call them again), and the last thread_fini() releases the state early. Whatever
// is left is released when the thread ends or, at the latest, by global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// All live states. Never destroyed, so that threads that end after static destruction can still use it.
struct Registry {
  std::mutex mu;
  std::unordered_set<State*> live;
  std::atomic<unsigned long> generation{0};  // incremented by global_fini(), which frees all states
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  State* state = nullptr;
  unsigned long generation = 0;
  long depth = 0;  // nesting of thread_init() calls

  // Releases the state if it is still registered. Drops it silently if global_fini() freed it already.
  void release() {
    Registry& r = registry();
    if (state != nullptr) {
      std::lock_guard<std::mutex> lock(r.mu);
      if (generation == r.generation.load() && r.live.erase(state) != 0) delete state;
      state = nullptr;
    }
    depth = 0;
  }

  State* get() {
    Registry& r = registry();
    if (state != nullptr && generation == r.generation.load(std::memory_order_acquire)) return state;
    std::lock_guard<std::mutex> lock(r.mu);
    if (state != nullptr && generation != r.generation.load()) {  // freed by global_fini()
      state = nullptr;
      depth = 0;
    }
    if (state == nullptr) {
      state = new State;
      generation = r.generation.load();
      r.live.insert(state);
    }
    return state;
  }

  ~Slot() { release(); }
};

inline thread_local Slot slot;

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states that are left. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mu);
  for (State* s : r.live) delete s;
  r.live.clear();
  r.generation.fetch_add(1, std::memory_order_release);
}

// Optional. Prepares the scratch state of the calling thread; calls nest.
inline void thread_init() {
  detail::slot.get();
  ++detail::slot.depth;
}

// Optional. Releases the scratch state of the calling thread when the outermost thread_init() is undone.
inline void thread_fini() {
  if (detail::slot.depth > 1) {
    --detail::slot.depth;
    return;
  }
  detail::slot.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  Table* t = detail::table.load();
  return detail::compute_with(t != nullptr ? detail::slot.get() : nullptr, t, x);
}

}  // namespace tabkit

#endif
