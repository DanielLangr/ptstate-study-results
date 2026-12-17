// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <mutex>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Pool of states (one per concurrently running computation) and the single table. The pool is owned
// explicitly and released by shutdown(), so it does not depend on thread-exit or static-destruction order
// (threads of any kind, dlopen/dlclose).
struct Node {
  State state;
  Node* next = nullptr;
};

struct Pool {
  std::mutex mu;
  Node* free_list = nullptr;
  Table* table = nullptr;
};

inline Pool& pool() {
  static Pool* p = new Pool;  // intentionally never destroyed; shutdown() releases its contents
  return *p;
}

}  // namespace detail

// Interface without explicit arguments: the library provides the table and a scratch state. Safe to call
// from any thread; a state is held by one call at a time.
inline long compute(long x) {
  detail::Pool& p = detail::pool();
  detail::Node* n;
  const Table* t;
  {
    std::lock_guard<std::mutex> lk(p.mu);
    if (!p.table) p.table = new Table;
    t = p.table;
    n = p.free_list;
    if (n) p.free_list = n->next;
  }
  if (!n) n = new detail::Node;  // expensive construction outside the lock
  long r = compute(n->state, *t, x);
  {
    std::lock_guard<std::mutex> lk(p.mu);
    n->next = p.free_list;
    p.free_list = n;
  }
  return r;
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread uses the library. Later calls of compute() rebuild what they need.
inline void shutdown() {
  detail::Pool& p = detail::pool();
  std::lock_guard<std::mutex> lk(p.mu);
  while (detail::Node* n = p.free_list) {
    p.free_list = n->next;
    delete n;
  }
  delete p.table;
  p.table = nullptr;
}

}  // namespace numkit

#endif
