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

// Library-owned table and a pool of idle states. States are not tied to threads (no thread_local, so any
// threading API works, and nothing runs at thread exit or after dlclose): a call takes an idle state from
// the pool, or builds one, and puts it back afterwards. The pool is as large as the peak concurrency.
// Everything is held by plain pointers, so nothing is destroyed implicitly; shutdown() releases it all.
struct PoolNode {
  State state;
  PoolNode* next = nullptr;
};

struct Globals {
  std::mutex mutex;
  Table* table = nullptr;
  PoolNode* idle = nullptr;
};

inline Globals& globals() {
  static Globals g;
  return g;
}

}  // namespace detail

// Same as compute(state, table, x), with the library's own table and a pooled scratch state.
inline long compute(long x) {
  detail::Globals& g = detail::globals();
  detail::PoolNode* node;
  const Table* table;
  {
    std::lock_guard<std::mutex> lock(g.mutex);
    if (g.table == nullptr) g.table = new Table();
    table = g.table;
    node = g.idle;
    if (node != nullptr) g.idle = node->next;
  }
  if (node == nullptr) node = new detail::PoolNode();
  long r = detail::compute_with(&node->state, table, x);
  {
    std::lock_guard<std::mutex> lock(g.mutex);
    node->next = g.idle;
    g.idle = node;
  }
  return r;
}

// Releases what the library holds: the pooled states and the table. Programs call it once, at their end,
// when no other thread uses the library (see README.md).
inline void shutdown() {
  detail::Globals& g = detail::globals();
  std::lock_guard<std::mutex> lock(g.mutex);
  while (g.idle != nullptr) {
    detail::PoolNode* n = g.idle;
    g.idle = n->next;
    delete n;
  }
  delete g.table;
  g.table = nullptr;
}

}  // namespace numkit

#endif
