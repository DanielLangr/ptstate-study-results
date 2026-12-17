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

// Library-owned resources: the table and a pool of idle states. A thread borrows a state for the duration of
// one call, so no state is used by two threads at once and nothing is tied to thread lifetime (no
// thread-local destructors, which break with dlclose and with thread pools of the host program).
struct Pool {
  std::mutex mu;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> idle;
};

inline Pool& pool() {
  static Pool p;
  return p;
}

}  // namespace detail

// Convenience interface: the library provides the table and a scratch state.
inline long compute(long x) {
  detail::Pool& p = detail::pool();
  std::unique_ptr<State> s;
  const Table* t;
  {
    std::lock_guard<std::mutex> g(p.mu);
    if (!p.table) p.table = std::make_unique<Table>();
    t = p.table.get();
    if (!p.idle.empty()) {
      s = std::move(p.idle.back());
      p.idle.pop_back();
    }
  }
  if (!s) s = std::make_unique<State>();
  long r = compute(*s, *t, x);
  std::lock_guard<std::mutex> g(p.mu);
  p.idle.push_back(std::move(s));
  return r;
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread uses the library.
inline void shutdown() {
  detail::Pool& p = detail::pool();
  std::lock_guard<std::mutex> g(p.mu);
  p.idle.clear();
  p.table.reset();
}

}  // namespace numkit

#endif
