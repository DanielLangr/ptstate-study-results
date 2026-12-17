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

// Process-wide registry: the one table and all states, owned here so that shutdown() can release them
// whatever threads used them. The registry itself is never destroyed (heap, not a static object), so
// thread-exit code that runs late cannot touch a dead registry; shutdown() empties it.
struct Registry {
  std::mutex mu;
  std::atomic<unsigned long> generation{1};  // changes at every shutdown; 0 is never valid
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> states;  // every live state, in use or idle
  std::vector<State*> idle;                    // states of exited threads, for reuse
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache. It is plain thread_local data, so it works for threads of any API; the destructor (run
// by the C++ runtime at thread exit, whichever API created the thread) hands the state back for reuse.
struct ThreadSlot {
  State* state = nullptr;
  const Table* table = nullptr;
  unsigned long generation = 0;
  ~ThreadSlot() {
    if (!state) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mu);
    if (generation == r.generation.load(std::memory_order_relaxed)) r.idle.push_back(state);
    state = nullptr;
  }
};

inline ThreadSlot& thread_slot() {
  static thread_local ThreadSlot slot;
  return slot;
}

}  // namespace detail

// Interface without arguments: the library provides the table and a per-thread scratch state.
inline long compute(long x) {
  detail::Registry& r = detail::registry();
  detail::ThreadSlot& slot = detail::thread_slot();
  if (slot.state == nullptr || slot.generation != r.generation.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(r.mu);
    if (!r.table) r.table = std::make_unique<Table>();
    if (!r.idle.empty()) {
      slot.state = r.idle.back();
      r.idle.pop_back();
    } else {
      r.states.push_back(std::make_unique<State>());
      slot.state = r.states.back().get();
    }
    slot.table = r.table.get();
    slot.generation = r.generation.load(std::memory_order_relaxed);
  }
  return detail::compute_with(slot.state, slot.table, x);
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread uses the library. Threads that call compute() afterwards get a new state and table.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mu);
  r.generation.fetch_add(1, std::memory_order_release);
  r.idle.clear();
  r.states.clear();
  r.table.reset();
}

}  // namespace numkit

#endif
