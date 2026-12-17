// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <memory>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// The table and a pool of idle states. Thread-agnostic: a call borrows a state for its duration, so it works
// with any kind of thread and holds no per-thread storage that could outlive the library. The registry is
// never destroyed (no static destructor, so no order problems at exit or dlclose); shutdown() releases its
// contents.
struct Registry {
  std::mutex mu;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> idle;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

}  // namespace detail

// Interface without arguments: the library provides the table and a scratch state.
inline long compute(long x) {
  detail::Registry& r = detail::registry();
  std::unique_ptr<State> st;
  const Table* t;
  {
    std::lock_guard<std::mutex> lk(r.mu);
    if (!r.table) r.table = std::make_unique<Table>();
    t = r.table.get();
    if (!r.idle.empty()) {
      st = std::move(r.idle.back());
      r.idle.pop_back();
    }
  }
  if (!st) st = std::make_unique<State>();
  long v = detail::compute_with(st.get(), t, x);
  std::lock_guard<std::mutex> lk(r.mu);
  r.idle.push_back(std::move(st));
  return v;
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other thread
// uses the library.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lk(r.mu);
  r.idle.clear();
  r.table.reset();
}

}  // namespace numkit

#endif
