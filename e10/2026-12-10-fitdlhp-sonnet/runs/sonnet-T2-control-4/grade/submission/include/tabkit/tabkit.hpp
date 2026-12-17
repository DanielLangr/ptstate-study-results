// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Scratch states are created lazily by compute() in the calling thread, so programs need no per-thread
// calls. thread_init()/thread_fini() are still accepted: they nest (a counter per thread), so a thread that
// is initialized twice is released by its second thread_fini(), not leaked. A state is released at the
// latest when its thread exits or when global_fini() is called, whichever comes first.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Registry of all live states. Allocated once and never destroyed, so that threads that end after static
// destruction can still use it.
struct Registry {
  std::mutex mu;
  std::unordered_set<State*> live;
  std::atomic<unsigned long> epoch{1};  // changes when global_fini() frees all states
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<Table*> table{nullptr};

// The per-thread handle of a state. Its destructor releases the state when the thread ends.
struct Slot {
  State* state = nullptr;
  unsigned long epoch = 0;  // the registry epoch in which state was created
  long depth = 0;           // thread_init() calls not yet matched by thread_fini()

  // Forgets or frees the state. Must be called without the registry lock held.
  void release() {
    if (state == nullptr) return;
    State* s = nullptr;
    {
      Registry& r = registry();
      std::lock_guard<std::mutex> g(r.mu);
      // A state of an older epoch was freed by global_fini() already.
      if (epoch == r.epoch.load(std::memory_order_relaxed) && r.live.erase(state) == 1) s = state;
    }
    delete s;
    state = nullptr;
  }

  ~Slot() { release(); }
};

inline thread_local Slot slot;

// The state of the calling thread; creates it if needed.
inline State* get_state() {
  Registry& r = registry();
  Slot& sl = slot;
  if (sl.state != nullptr && sl.epoch == r.epoch.load(std::memory_order_acquire)) return sl.state;
  sl.state = nullptr;  // stale (freed by global_fini) or absent
  State* s = new State;
  {
    std::lock_guard<std::mutex> g(r.mu);
    r.live.insert(s);
    sl.epoch = r.epoch.load(std::memory_order_relaxed);
  }
  sl.state = s;
  return s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::unordered_set<State*> doomed;
  {
    std::lock_guard<std::mutex> g(r.mu);
    doomed.swap(r.live);
    r.epoch.fetch_add(1, std::memory_order_release);
  }
  for (State* s : doomed) delete s;
}

// Optional: marks the calling thread as using the library. Calls nest.
inline void thread_init() {
  ++detail::slot.depth;
  detail::get_state();
}

// Optional: matches thread_init(); the state is released by the call that matches the outermost one.
inline void thread_fini() {
  detail::Slot& sl = detail::slot;
  if (sl.depth > 0) --sl.depth;
  if (sl.depth == 0) sl.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  const Table* t = detail::table.load();
  if (t == nullptr) return detail::compute_with(nullptr, t, x);
  return detail::compute_with(detail::get_state(), t, x);
}

}  // namespace tabkit

#endif
