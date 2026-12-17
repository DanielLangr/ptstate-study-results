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

// Owns the table and all states. States are handed to threads on first use and returned to a pool when the
// thread ends, so the number of states follows the number of concurrent threads. shutdown() destroys
// everything, including states of threads that are still alive (e.g. pooled OpenMP workers).
struct Registry {
  std::mutex mutex;
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> owned;
  std::vector<State*> pool;
  std::atomic<unsigned long> generation{0};

  ~Registry() { release(); }

  void release() {
    std::lock_guard<std::mutex> lock(mutex);
    generation.fetch_add(1);
    pool.clear();
    owned.clear();
    table.reset();
  }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

struct ThreadSlot {
  State* state = nullptr;
  const Table* table = nullptr;
  unsigned long generation = 0;

  ~ThreadSlot() {
    if (state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (r.generation.load() == generation) r.pool.push_back(state);
  }

  void acquire() {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.table) r.table = std::make_unique<Table>();
    if (r.pool.empty()) {
      r.owned.push_back(std::make_unique<State>());
      state = r.owned.back().get();
    } else {
      state = r.pool.back();
      r.pool.pop_back();
    }
    table = r.table.get();
    generation = r.generation.load();
  }
};

}  // namespace detail

// Interface without explicit arguments: the library provides the table and a per-thread state.
inline long compute(long x) {
  thread_local detail::ThreadSlot slot;
  if (slot.state == nullptr || slot.generation != detail::registry().generation.load()) slot.acquire();
  return detail::compute_with(slot.state, slot.table, x);
}

// Releases what the library holds: the table and all states. Programs call it once, at their end, when no
// other thread is using the library (see README.md).
inline void shutdown() { detail::registry().release(); }

}  // namespace numkit

#endif
