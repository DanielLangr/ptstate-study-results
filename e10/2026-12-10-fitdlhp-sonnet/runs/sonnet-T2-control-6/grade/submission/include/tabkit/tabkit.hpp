// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

// A state of some thread, linked into the registry so that global_fini() can release all of them.
struct Node {
  State state;
  Node* prev = nullptr;
  Node* next = nullptr;
};

inline std::atomic<Table*> table{nullptr};
inline std::mutex registry_mutex;
inline Node* registry_head = nullptr;
// Incremented by global_fini(); a thread's pointer of an older epoch refers to a state that is freed.
inline std::atomic<unsigned long> epoch{0};

// Must be called with registry_mutex held.
inline void unlink_and_delete(Node* n) {
  if (n->prev) n->prev->next = n->next; else registry_head = n->next;
  if (n->next) n->next->prev = n->prev;
  delete n;
}

// The state of the calling thread, built on first use; released at thread exit if still alive.
struct Slot {
  Node* node = nullptr;
  unsigned long born = 0;

  // Drops a pointer that global_fini() has freed.
  Node* current() {
    if (node && born != epoch.load(std::memory_order_acquire)) node = nullptr;
    return node;
  }
  void release() {
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (current()) unlink_and_delete(node);
    node = nullptr;
  }
  State* get() {
    if (Node* n = current()) return &n->state;
    Node* n = new Node;
    std::lock_guard<std::mutex> lock(registry_mutex);
    n->next = registry_head;
    if (registry_head) registry_head->prev = n;
    registry_head = n;
    node = n;
    born = epoch.load(std::memory_order_relaxed);
    return &n->state;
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

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  std::lock_guard<std::mutex> lock(detail::registry_mutex);
  while (detail::registry_head) detail::unlink_and_delete(detail::registry_head);
  detail::epoch.fetch_add(1, std::memory_order_release);
}

// Optional: builds the scratch state of the calling thread now (it is built on first use otherwise).
// Does nothing if the thread has a state already.
inline void thread_init() { (void)detail::slot().get(); }

// Optional: releases the scratch state of the calling thread (a later compute() builds a new one).
inline void thread_fini() { detail::slot().release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::slot().get(), detail::table, x); }

}  // namespace tabkit

#endif
