// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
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

struct Slot;

// All live slots. Allocated once and never destroyed, so that threads that end after static destruction
// (or after the library was unloaded) still find it.
struct Registry {
  std::mutex mutex;
  std::vector<Slot*> slots;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The scratch state of one thread. It is created on first use by any thread, however the thread was
// created, and is released by thread_fini(), by the end of the thread, or by global_fini(), whichever
// comes first.
struct Slot {
  std::atomic<State*> state{nullptr};
  bool registered = false;

  Slot() = default;
  Slot(const Slot&) = delete;
  Slot& operator=(const Slot&) = delete;
  ~Slot() {
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      r.slots.erase(std::remove(r.slots.begin(), r.slots.end(), this), r.slots.end());
    }
    release();
  }

  State* get() {
    State* s = state.load(std::memory_order_acquire);
    return s != nullptr ? s : create();
  }

  State* create() {
    State* s = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!registered) {
      r.slots.push_back(this);
      registered = true;
    }
    state.store(s, std::memory_order_release);
    return s;
  }

  void release() { delete state.exchange(nullptr); }
};

inline Slot& slot() {
  static thread_local Slot s;
  return s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the scratch states of all threads. Call once, at the end of main.
inline void global_fini() {
  {
    detail::Registry& r = detail::registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    for (detail::Slot* s : r.slots) s->release();
  }
  delete detail::table.exchange(nullptr);
}

// Optional: builds the scratch state of the calling thread now (compute() does it on first use otherwise).
// Does nothing if the thread has a state already.
inline void thread_init() { detail::slot().get(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() { detail::slot().release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::slot().get(), detail::table, x); }

}  // namespace tabkit

#endif
