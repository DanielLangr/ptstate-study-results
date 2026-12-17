// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Registry of the per-thread slots. Slots are linked while their thread lives, so that global_fini() can
// release the states of threads that never call thread_fini() and may not have exited yet (thread pools).
struct Slot;
inline std::mutex registry_mutex;
inline Slot* registry_head = nullptr;

// Per-thread slot. The state is built on first use. The destructor runs when the thread exits, whatever
// API created the thread, and releases the state of a thread that did not release it.
struct Slot {
  std::atomic<State*> state{nullptr};
  Slot* prev = nullptr;
  Slot* next = nullptr;

  Slot() {
    std::lock_guard<std::mutex> lock(registry_mutex);
    next = registry_head;
    if (next) next->prev = this;
    registry_head = this;
  }
  ~Slot() {
    {
      std::lock_guard<std::mutex> lock(registry_mutex);
      if (prev) prev->next = next; else registry_head = next;
      if (next) next->prev = prev;
    }
    release();
  }
  Slot(const Slot&) = delete;
  Slot& operator=(const Slot&) = delete;

  State* get() {
    State* s = state.load(std::memory_order_acquire);
    if (s == nullptr) {
      s = new State;
      state.store(s, std::memory_order_release);
    }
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

// Releases the global table and the states of all threads. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  std::lock_guard<std::mutex> lock(detail::registry_mutex);
  for (detail::Slot* s = detail::registry_head; s; s = s->next) s->release();
}

// Optional: builds the scratch state of the calling thread now; otherwise compute() builds it on first use.
inline void thread_init() { detail::slot().get(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() { detail::slot().release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::slot().get(), detail::table, x); }

}  // namespace tabkit

#endif
