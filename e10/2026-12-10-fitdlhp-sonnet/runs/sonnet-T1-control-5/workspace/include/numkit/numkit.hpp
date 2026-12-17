// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Everything the library holds. Allocated once and never destroyed, so that it outlives the thread-local
// holders of threads that end late (at process exit); shutdown() empties it.
struct Registry {
  std::mutex mutex;
  std::vector<State*> all;   // every state that exists
  std::vector<State*> idle;  // states of ended threads, for reuse
  std::atomic<Table*> table{nullptr};
  std::atomic<unsigned long> generation{0};  // incremented by shutdown()
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The state of the calling thread. It returns to the idle list when the thread ends, unless shutdown() has
// released it in the meantime (the generation differs).
struct Holder {
  State* state = nullptr;
  unsigned long generation = 0;
  ~Holder() {
    if (!state) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (generation == r.generation.load()) r.idle.push_back(state);
  }
};

inline long compute_default(long x) {
  Registry& r = registry();
  thread_local Holder holder;
  unsigned long gen = r.generation.load(std::memory_order_acquire);
  Table* table = r.table.load(std::memory_order_acquire);
  if (!table || !holder.state || holder.generation != gen) {
    std::lock_guard<std::mutex> lock(r.mutex);
    gen = r.generation.load();
    table = r.table.load();
    if (!table) {
      table = new Table;
      r.table.store(table, std::memory_order_release);
    }
    if (!holder.state || holder.generation != gen) {
      State* s;
      if (!r.idle.empty()) {
        s = r.idle.back();
        r.idle.pop_back();
      } else {
        s = new State;
        r.all.push_back(s);
      }
      holder.state = s;
      holder.generation = gen;
    }
  }
  return compute_with(holder.state, table, x);
}

}  // namespace detail

// Computes with the library's own table and a state of the calling thread.
inline long compute(long x) { return detail::compute_default(x); }

// Releases what the library holds: all states and the table. Programs call it once, at their end, when no
// other thread uses the library (see README.md).
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  r.generation.fetch_add(1);
  for (State* s : r.all) delete s;
  std::vector<State*>().swap(r.all);
  std::vector<State*>().swap(r.idle);
  delete r.table.exchange(nullptr);
}

}  // namespace numkit

#endif
