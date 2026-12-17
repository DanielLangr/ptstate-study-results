// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

struct Node {
  State state;
  Node* prev = nullptr;
  Node* next = nullptr;
};

// Registry of the global table and of the per-thread states. Constant-initialized, so it is usable at any
// time, also from thread-exit destructors.
struct Registry {
  std::mutex mu;
  Node* head = nullptr;
  Table* table = nullptr;
  std::atomic<const Table*> table_fast{nullptr};
  std::atomic<unsigned long> epoch{1};  // changed by shutdown(); invalidates all thread bindings
};

inline Registry g_registry;

// Binding of an OS thread to its state. Works for threads created by any API: the state is created on
// first use and released by the destructor when the thread exits (or earlier by shutdown()).
struct Binding {
  Node* node = nullptr;
  unsigned long epoch = 0;
  ~Binding() {
    if (node == nullptr) return;
    Registry& r = g_registry;
    std::lock_guard<std::mutex> lock(r.mu);
    if (epoch != r.epoch.load(std::memory_order_relaxed)) return;  // shutdown() already released it
    if (node->prev) node->prev->next = node->next; else r.head = node->next;
    if (node->next) node->next->prev = node->prev;
    delete node;
    node = nullptr;
  }
};

inline thread_local Binding t_binding;

inline long compute_implicit(long x) {
  Registry& r = g_registry;
  Binding& b = t_binding;
  if (b.node == nullptr || b.epoch != r.epoch.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(r.mu);
    if (r.table == nullptr) {
      r.table = new Table();
      r.table_fast.store(r.table, std::memory_order_release);
    }
    Node* n = new Node();
    n->next = r.head;
    if (r.head) r.head->prev = n;
    r.head = n;
    b.node = n;
    b.epoch = r.epoch.load(std::memory_order_relaxed);
  }
  return compute_with(&b.node->state, r.table_fast.load(std::memory_order_acquire), x);
}

}  // namespace detail

// Implicit interface: the library provides the table and a per-thread state.
inline long compute(long x) { return detail::compute_implicit(x); }

// Releases what the library holds: the table and the states of all threads. Programs call it once, at
// their end, when no other thread uses the library (see README.md).
inline void shutdown() {
  detail::Registry& r = detail::g_registry;
  std::lock_guard<std::mutex> lock(r.mu);
  r.epoch.fetch_add(1, std::memory_order_release);
  for (detail::Node* n = r.head; n != nullptr;) {
    detail::Node* next = n->next;
    delete n;
    n = next;
  }
  r.head = nullptr;
  r.table_fast.store(nullptr, std::memory_order_relaxed);
  delete r.table;
  r.table = nullptr;
}

}  // namespace numkit

#endif
