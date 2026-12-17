// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Library-owned resources: the global table and a pool of idle states. Plain pointers, no thread_local and no
// static objects with destructors, so nothing runs at thread exit or at unload; shutdown() frees everything.
struct Registry {
  std::mutex mu;
  Table* table = nullptr;
  std::vector<State*>* idle = nullptr;
};

inline Registry& registry() {
  static Registry r;
  return r;
}

}  // namespace detail

// Interface without explicit arguments: the library provides the table and the states. Each call takes a state
// from the pool (or builds one), so a state is never used by two threads at the same time.
inline long compute(long x) {
  auto& r = detail::registry();
  State* s = nullptr;
  const Table* t;
  {
    std::lock_guard<std::mutex> lock(r.mu);
    if (!r.table) r.table = new Table();
    t = r.table;
    if (r.idle && !r.idle->empty()) {
      s = r.idle->back();
      r.idle->pop_back();
    }
  }
  if (!s) s = new State();
  long result = detail::compute_with(s, t, x);
  {
    std::lock_guard<std::mutex> lock(r.mu);
    if (!r.idle) r.idle = new std::vector<State*>();
    r.idle->push_back(s);
  }
  return result;
}

// Releases what the library holds. Programs call it once, at their end, when no other thread uses the library.
inline void shutdown() {
  auto& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mu);
  if (r.idle) {
    for (State* s : *r.idle) delete s;
    delete r.idle;
    r.idle = nullptr;
  }
  delete r.table;
  r.table = nullptr;
}

}  // namespace numkit

#endif
