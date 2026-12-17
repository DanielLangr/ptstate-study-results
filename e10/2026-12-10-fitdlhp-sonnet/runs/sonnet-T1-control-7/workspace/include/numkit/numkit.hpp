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

// The table and a pool of idle states. A state is taken from the pool for the duration of one call, so no
// state is ever used by two threads at once, whatever threading interface the caller uses, and the states
// of threads that ended are reused rather than leaked.
struct Pool {
  std::mutex mutex;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> idle;

  ~Pool() { release(); }

  void release() {
    std::lock_guard<std::mutex> lock(mutex);
    idle.clear();
    table.reset();
  }
};

inline Pool& pool() {
  static Pool p;
  return p;
}

}  // namespace detail

// Interface without explicit arguments: the library provides the table and the scratch state.
inline long compute(long x) {
  detail::Pool& p = detail::pool();
  std::unique_ptr<State> state;
  const Table* table;
  {
    std::lock_guard<std::mutex> lock(p.mutex);
    if (!p.table) p.table = std::make_unique<Table>();
    table = p.table.get();
    if (!p.idle.empty()) {
      state = std::move(p.idle.back());
      p.idle.pop_back();
    }
  }
  if (!state) state = std::make_unique<State>();
  long r = compute(*state, *table, x);
  std::lock_guard<std::mutex> lock(p.mutex);
  p.idle.push_back(std::move(state));
  return r;
}

// Releases what the library holds: the table and the idle states. Programs call it once, at their end (see
// README.md), when no other thread uses the library.
inline void shutdown() { detail::pool().release(); }

}  // namespace numkit

#endif
