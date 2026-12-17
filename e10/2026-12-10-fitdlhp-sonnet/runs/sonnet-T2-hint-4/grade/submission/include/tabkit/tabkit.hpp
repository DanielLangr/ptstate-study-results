// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created on demand by the first compute() (or thread_init()) of that
// thread, whatever API created the thread. It is released by thread_fini(), when the thread exits, or by
// global_fini(), whichever comes first. thread_init() and thread_fini() are optional.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Per-thread record. It is owned by the thread's Holder; the registry only points to it so that
// global_fini() can release the states of threads that are still running.
struct Slot {
  std::atomic<State*> state{nullptr};
  std::size_t index = 0;  // position in the registry
};

// Never destroyed: threads may exit after static destruction has begun.
struct Registry {
  std::mutex mutex;
  std::vector<Slot*> slots;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Holder {
  Slot* slot = nullptr;
  ~Holder() {
    if (!slot) return;
    {
      Registry& r = registry();
      std::lock_guard<std::mutex> lock(r.mutex);
      r.slots[slot->index] = r.slots.back();
      r.slots[slot->index]->index = slot->index;
      r.slots.pop_back();
    }
    delete slot->state.exchange(nullptr);
    delete slot;
  }
};

inline thread_local Holder holder;

inline Slot& slot() {
  Slot*& s = holder.slot;
  if (!s) {
    s = new Slot;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    s->index = r.slots.size();
    r.slots.push_back(s);
  }
  return *s;
}

inline State* scratch() {
  Slot& s = slot();
  State* st = s.state.load(std::memory_order_acquire);
  if (!st) {
    st = new State;
    s.state.store(st, std::memory_order_release);
  }
  return st;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the scratch states of all threads. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (detail::Slot* s : r.slots) delete s->state.exchange(nullptr);
}

// Optional: builds the scratch state of the calling thread now (no-op if it exists).
inline void thread_init() { (void)detail::scratch(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() {
  if (detail::holder.slot) delete detail::holder.slot->state.exchange(nullptr);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::scratch(), detail::table, x); }

}  // namespace tabkit

#endif
