// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created on first use, so programs need no per-thread calls. thread_init()
// and thread_fini() remain as optional hints: thread_init() is idempotent, and thread_fini() releases the
// state early (a later compute() in that thread creates a new one). States of threads that exit are released
// by a thread-local destructor, and global_fini() releases all remaining states, so none outlives the library.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

struct Node {
  State state;
  Node* prev = nullptr;
  Node* next = nullptr;
};

// All live states. Allocated once and never destroyed, so that threads ending after static destruction
// (or after global_fini) can still use it.
struct Registry {
  std::mutex mu;
  Node* head = nullptr;
  unsigned long epoch = 0;  // incremented by global_fini; states of older epochs are gone
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<Table*> table{nullptr};
inline std::atomic<unsigned long> current_epoch{0};

// Releases the state of the calling thread at thread exit.
struct Slot {
  Node* node = nullptr;
  unsigned long epoch = 0;
  ~Slot() { release(); }

  void release() {
    Node* n = node;
    node = nullptr;
    if (n == nullptr) return;
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mu);
      if (epoch != r.epoch) return;  // global_fini() deleted it already
      if (n->prev) n->prev->next = n->next; else r.head = n->next;
      if (n->next) n->next->prev = n->prev;
    }
    delete n;
  }
};

inline thread_local Slot slot;

inline State* acquire() {
  Slot& s = slot;
  if (s.node != nullptr) {
    if (s.epoch == current_epoch.load(std::memory_order_acquire)) return &s.node->state;
    s.node = nullptr;  // freed by global_fini()
  }
  Node* n = new Node;
  Registry& r = registry();
  {
    std::lock_guard<std::mutex> lock(r.mu);
    n->next = r.head;
    if (r.head) r.head->prev = n;
    r.head = n;
    s.epoch = r.epoch;
  }
  s.node = n;
  return &n->state;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { delete detail::table.exchange(new Table); }

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  detail::Node* list;
  {
    std::lock_guard<std::mutex> lock(r.mu);
    list = r.head;
    r.head = nullptr;
    ++r.epoch;
    detail::current_epoch.store(r.epoch, std::memory_order_release);
  }
  while (list) {
    detail::Node* next = list->next;
    delete list;
    list = next;
  }
}

// Makes sure the calling thread has a scratch state. Optional; safe to call any number of times.
inline void thread_init() { detail::acquire(); }

// Releases the scratch state of the calling thread. Optional; the thread may keep using the library.
inline void thread_fini() { detail::slot.release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::acquire(), detail::table, x); }

}  // namespace tabkit

#endif
