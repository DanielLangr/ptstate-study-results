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

// The table and a pool of idle states, shared by all threads. No thread-local storage is used, so this works
// with threads from any API (pthreads, std::thread, OpenMP pools, ...), and nothing is left behind in threads
// that outlive the library or shutdown().
struct Registry {
  std::mutex mutex;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> idle;

  void release() {
    std::lock_guard<std::mutex> lock(mutex);
    idle.clear();
    table.reset();
  }
  ~Registry() { release(); }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

}  // namespace detail

// Interface without arguments: the library provides the table and a scratch state. A state is taken from the
// pool for the duration of the call, so no state is ever used by two threads at the same time.
inline long compute(long x) {
  detail::Registry& r = detail::registry();
  std::unique_ptr<State> state;
  const Table* table;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.table) r.table = std::make_unique<Table>();
    table = r.table.get();
    if (!r.idle.empty()) {
      state = std::move(r.idle.back());
      r.idle.pop_back();
    }
  }
  if (!state) state = std::make_unique<State>();
  long result = detail::compute_with(state.get(), table, x);
  std::lock_guard<std::mutex> lock(r.mutex);
  r.idle.push_back(std::move(state));
  return result;
}

// Releases what the library holds: the table and the pooled states. Programs call it once, at their end (see
// README.md), when no other thread is using the library.
inline void shutdown() { detail::registry().release(); }

}  // namespace numkit

#endif
