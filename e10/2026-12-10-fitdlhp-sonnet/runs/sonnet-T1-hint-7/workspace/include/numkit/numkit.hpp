// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Bumped by every release of the library's resources; per-thread leases of an older generation are stale.
// Trivially destructible, so that it stays usable at any time of thread exit and library unload.
inline std::atomic<unsigned long> generation{1};

// The table and all states the library created. States are owned here, not by threads: a thread only
// borrows one, and gives it back when it ends. Threads that never end (thread pools) therefore do not keep
// states beyond shutdown().
struct Registry {
  std::mutex mutex;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> states;
  std::vector<State*> free_states;

  ~Registry() { release(); }

  void release() {
    std::lock_guard<std::mutex> lock(mutex);
    generation.fetch_add(1);
    free_states.clear();
    states.clear();
    table.reset();
  }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

// The state and table borrowed by the calling thread (whatever API created the thread).
struct Lease {
  State* state = nullptr;
  const Table* table = nullptr;
  unsigned long gen = 0;

  ~Lease() {
    if (state == nullptr || gen != generation.load()) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (gen == generation.load()) r.free_states.push_back(state);
  }

  void acquire() {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.table) r.table = std::make_unique<Table>();
    if (r.free_states.empty()) {
      r.states.push_back(std::make_unique<State>());
      state = r.states.back().get();
    } else {
      state = r.free_states.back();
      r.free_states.pop_back();
    }
    table = r.table.get();
    gen = generation.load();
  }
};

inline Lease& lease() {
  static thread_local Lease l;
  return l;
}

}  // namespace detail

// Interface without arguments: the library provides the table and the state of the calling thread.
inline long compute(long x) {
  detail::Lease& l = detail::lease();
  if (l.state == nullptr || l.gen != detail::generation.load()) l.acquire();
  return compute(*l.state, *l.table, x);
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread uses the library.
inline void shutdown() { detail::registry().release(); }

}  // namespace numkit

#endif
