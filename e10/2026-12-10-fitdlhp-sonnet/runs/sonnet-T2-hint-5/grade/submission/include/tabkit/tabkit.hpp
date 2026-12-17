// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Scratch states are created lazily, by the first compute() of any thread (however the thread was
// created), and are owned by a registry. A state is released by thread_fini(), when its thread exits, or
// by global_fini(), whichever comes first. thread_init() and thread_fini() remain supported but optional.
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

// Registry of live states. Lock-protected; never destroyed, so that threads ending after static
// destruction (or after global_fini) can still use it.
struct Registry {
  std::mutex mutex;
  Node* head = nullptr;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<Table*> table{nullptr};
// Incremented by global_fini(); a thread's state from an older epoch has been released already.
inline std::atomic<unsigned long> epoch{0};

// Caller holds the registry lock.
inline void unlink(Registry& r, Node* n) {
  if (n->prev) n->prev->next = n->next;
  else r.head = n->next;
  if (n->next) n->next->prev = n->prev;
}

struct Holder {
  Node* node = nullptr;
  unsigned long node_epoch = 0;

  // Releases the state of this thread if it is still registered.
  void release() {
    if (node == nullptr) return;
    Registry& r = registry();
    Node* dead = nullptr;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      if (node_epoch == epoch.load(std::memory_order_acquire)) {
        unlink(r, node);
        dead = node;
      }
    }
    delete dead;
    node = nullptr;
  }

  State* get() {
    unsigned long e = epoch.load(std::memory_order_acquire);
    if (node != nullptr && node_epoch == e) return &node->state;
    node = nullptr;  // stale: global_fini() has deleted it
    Registry& r = registry();
    Node* n = new Node;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      node_epoch = epoch.load(std::memory_order_acquire);
      n->next = r.head;
      if (r.head) r.head->prev = n;
      r.head = n;
    }
    node = n;
    return &n->state;
  }

  ~Holder() { release(); }
};

inline Holder& holder() {
  static thread_local Holder h;
  return h;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states. Call once, at the end of main, when no other thread
// uses the library.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  detail::Node* list;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    list = r.head;
    r.head = nullptr;
    detail::epoch.fetch_add(1, std::memory_order_acq_rel);
  }
  while (list) {
    detail::Node* next = list->next;
    delete list;
    list = next;
  }
  delete detail::table.exchange(nullptr);
}

// Optional: builds the scratch state of the calling thread (no-op if it exists).
inline void thread_init() { (void)detail::holder().get(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() { detail::holder().release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  const Table* t = detail::table.load(std::memory_order_acquire);
  return detail::compute_with(t ? detail::holder().get() : nullptr, t, x);
}

}  // namespace tabkit

#endif
