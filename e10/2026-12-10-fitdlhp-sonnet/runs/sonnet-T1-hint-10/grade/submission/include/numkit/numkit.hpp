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

// Process-wide registry of the table and of all states. It is deliberately never destroyed, so that
// thread-exit destructors of any thread can use it at any time, whatever the order of static destruction.
struct Registry {
  std::mutex mu;
  std::atomic<Table*> table{nullptr};
  std::atomic<unsigned long> generation{0};  // incremented by shutdown(); invalidates cached states
  std::vector<State*> all;                   // every live state
  std::vector<State*> idle;                  // states whose thread has exited
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache. Its destructor only returns the state to the idle pool (nothing is destroyed), so
// threads that exit before shutdown() do not leak states without bound.
struct Slot {
  State* state = nullptr;
  unsigned long generation = 0;
  ~Slot() {
    if (!state) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mu);
    if (generation == r.generation.load()) r.idle.push_back(state);
  }
};

inline long compute_implicit(long x) {
  thread_local Slot slot;
  Registry& r = registry();
  Table* t = r.table.load(std::memory_order_acquire);
  if (!t || !slot.state || slot.generation != r.generation.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(r.mu);
    if (!(t = r.table.load())) {
      t = new Table;
      r.table.store(t, std::memory_order_release);
    }
    unsigned long g = r.generation.load();
    if (!slot.state || slot.generation != g) {
      if (!r.idle.empty()) {
        slot.state = r.idle.back();
        r.idle.pop_back();
      } else {
        slot.state = new State;
        r.all.push_back(slot.state);
      }
      slot.generation = g;
    }
  }
  return compute_with(slot.state, t, x);
}

}  // namespace detail

// Implicit interface: the library provides the table and a per-thread scratch state.
inline long compute(long x) { return detail::compute_implicit(x); }

// Releases what the library holds: all states and the table. Programs call it once, at their end, with no
// other thread using the library.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mu);
  r.generation.fetch_add(1);
  for (State* s : r.all) delete s;
  r.all.clear();
  r.idle.clear();
  delete r.table.exchange(nullptr);
}

}  // namespace numkit

#endif
