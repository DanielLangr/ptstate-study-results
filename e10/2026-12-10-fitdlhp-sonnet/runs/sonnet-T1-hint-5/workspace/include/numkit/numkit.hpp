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

// Library-owned resources: the table, and a pool of idle states. No per-thread storage is used, so the
// result does not depend on how a thread was created or when it ends; a state is owned by one call at a
// time. Objects are heap-allocated and released only by shutdown(), never by static destruction.
struct Registry {
  std::mutex mutex;
  Table* table = nullptr;
  std::vector<State*> idle;
};

inline Registry& registry() {
  static Registry* r = new Registry;  // intentionally never destroyed
  return *r;
}

}  // namespace detail

// Interface without explicit arguments: the library provides the table and a scratch state.
inline long compute(long x) {
  detail::Registry& r = detail::registry();
  const Table* t;
  State* s = nullptr;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.table) r.table = new Table;
    t = r.table;
    if (!r.idle.empty()) {
      s = r.idle.back();
      r.idle.pop_back();
    }
  }
  if (!s) s = new State;
  long result = detail::compute_with(s, t, x);
  std::lock_guard<std::mutex> lock(r.mutex);
  r.idle.push_back(s);
  return result;
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread is using the library.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (State* s : r.idle) delete s;
  r.idle.clear();
  delete r.table;
  r.table = nullptr;
}

}  // namespace numkit

#endif
