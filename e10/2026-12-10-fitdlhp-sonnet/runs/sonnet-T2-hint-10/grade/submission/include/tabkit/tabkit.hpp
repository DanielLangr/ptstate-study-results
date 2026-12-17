// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Scratch states are created lazily by the first compute() of a thread, so programs need no per-thread
// calls. thread_init() and thread_fini() remain as optional hints: thread_init() is idempotent, and
// thread_fini() releases the state early. States of threads that end without thread_fini() are released
// when the thread exits, and the states of all remaining threads are released by global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Per-thread record. Its state is owned by the record; the registry lets global_fini() release the states
// of threads that are still alive.
struct Node {
  State* state = nullptr;  // changed only by the owning thread, or by global_fini() with the lock held
};

struct Registry {
  std::mutex mutex;
  std::unordered_set<Node*> nodes;
};

// Never destroyed, so that thread-exit and process-exit code can use it safely.
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<Table*> table{nullptr};

struct Guard {
  Node* node = nullptr;
  ~Guard() {
    if (!node) return;
    Registry& r = registry();
    State* s;
    {
      std::lock_guard<std::mutex> lock(r.mutex);
      r.nodes.erase(node);
      s = node->state;
    }
    delete s;
    delete node;
  }
};

inline thread_local Guard guard;

inline Node& node() {
  if (!guard.node) {
    Node* n = new Node;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.nodes.insert(n);
    guard.node = n;
  }
  return *guard.node;
}

inline State* scratch() {
  Node& n = node();
  if (!n.state) {
    State* s = new State;
    std::lock_guard<std::mutex> lock(registry().mutex);
    n.state = s;
  }
  return n.state;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the scratch states of all threads. Call once, at the end of main, when no
// thread uses the library any more.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (detail::Node* n : r.nodes) {
    delete n->state;
    n->state = nullptr;
  }
}

// Optional: builds the scratch state of the calling thread if it does not exist yet.
inline void thread_init() { detail::scratch(); }

// Optional: releases the scratch state of the calling thread; a later compute() builds a new one.
inline void thread_fini() {
  if (!detail::guard.node) return;
  detail::Node& n = *detail::guard.node;
  State* s;
  {
    std::lock_guard<std::mutex> lock(detail::registry().mutex);
    s = n.state;
    n.state = nullptr;
  }
  delete s;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::scratch(), detail::table, x); }

}  // namespace tabkit

#endif
