// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

// A state with its place in the registry of all live states. The registry lets global_fini() release the
// states of threads that are still running (thread pools), so that nothing is left when the library is
// unloaded or the program ends.
struct Node {
  State state;
  Node* prev = nullptr;
  Node* next = nullptr;
};

inline std::atomic<Table*> table{nullptr};
// Incremented by global_fini(); a thread's pointer from an older generation was freed and is ignored.
inline std::atomic<unsigned long> generation{0};
inline std::mutex registry_mutex;
inline Node* registry_head = nullptr;  // guarded by registry_mutex

// Per-thread pointer; trivially constructible and destructible, so the fast path needs no TLS guard.
struct Slot {
  Node* node;
  unsigned long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the calling thread, if it still exists.
inline void release() {
  std::lock_guard<std::mutex> lock(registry_mutex);
  Node* n = slot.node;
  if (n != nullptr && slot.gen == generation.load(std::memory_order_relaxed)) {
    if (n->prev != nullptr) n->prev->next = n->next;
    else registry_head = n->next;
    if (n->next != nullptr) n->next->prev = n->prev;
    delete n;
  }
  slot.node = nullptr;
}

// Releases the state when the thread ends, whichever API created the thread.
struct ExitGuard {
  bool armed = false;
  ~ExitGuard() {
    if (armed) release();
  }
};
inline thread_local ExitGuard exit_guard;

// The state of the calling thread; built on first use. Calling thread_init() first is not needed.
inline State* acquire() {
  if (slot.node != nullptr && slot.gen == generation.load(std::memory_order_acquire)) return &slot.node->state;
  Node* n = new Node;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    n->next = registry_head;
    if (registry_head != nullptr) registry_head->prev = n;
    registry_head = n;
    slot.node = n;
    slot.gen = generation.load(std::memory_order_relaxed);
  }
  exit_guard.armed = true;  // registers the thread-exit destructor
  return &n->state;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  if (detail::table.load() != nullptr) return;
  detail::table = new Table;
}

// Releases the global table and all states. Call once, at the end of main.
inline void global_fini() {
  {
    std::lock_guard<std::mutex> lock(detail::registry_mutex);
    detail::generation.fetch_add(1, std::memory_order_release);
    for (detail::Node* n = detail::registry_head; n != nullptr;) {
      detail::Node* next = n->next;
      delete n;
      n = next;
    }
    detail::registry_head = nullptr;
  }
  delete detail::table.exchange(nullptr);
}

// Optional: builds the scratch state of the calling thread now (no-op if it exists). compute() builds it on
// first use anyway.
inline void thread_init() { (void)detail::acquire(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() { detail::release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::acquire(), detail::table, x); }

}  // namespace tabkit

#endif
