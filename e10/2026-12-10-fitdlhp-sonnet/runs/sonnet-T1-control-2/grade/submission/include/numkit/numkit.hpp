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

namespace detail {

// What the library holds: the one table, every state, and the states of finished threads for reuse.
// The registry is allocated once and never destroyed, so that threads that end late (after the static
// destructors, or after shutdown) can still use it safely. Mutable members are guarded by `m`.
struct Registry {
  std::mutex m;
  std::atomic<unsigned long> epoch{0};  // incremented by shutdown(); invalidates thread-local bindings
  std::unique_ptr<Table> table;
  std::vector<std::unique_ptr<State>> all;  // owns every state
  std::vector<State*> idle;                 // states whose thread has ended
};

inline Registry& registry() {
  static Registry* r = new Registry;  // intentionally leaked
  return *r;
}

// Binding of the calling thread to a state. Returns the state to the pool when the thread ends.
struct Binding {
  State* state = nullptr;
  const Table* table = nullptr;
  unsigned long epoch = 0;
  ~Binding() {
    if (!state) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> g(r.m);
    if (r.epoch.load(std::memory_order_relaxed) == epoch) r.idle.push_back(state);
  }
};

inline Binding& bind_thread() {
  thread_local Binding b;
  Registry& r = registry();
  if (b.state && b.epoch == r.epoch.load(std::memory_order_acquire)) return b;
  std::lock_guard<std::mutex> g(r.m);
  if (!r.table) r.table = std::make_unique<Table>();
  State* s;
  if (!r.idle.empty()) {
    s = r.idle.back();
    r.idle.pop_back();
  } else {
    r.all.push_back(std::make_unique<State>());
    s = r.all.back().get();
  }
  b.state = s;
  b.table = r.table.get();
  b.epoch = r.epoch.load(std::memory_order_relaxed);
  return b;
}

}  // namespace detail

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface without arguments: the library provides the table and a state for the calling thread.
inline long compute(long x) {
  detail::Binding& b = detail::bind_thread();
  return detail::compute_with(b.state, b.table, x);
}

// Releases what the library holds. Programs call it once, at their end (see README.md), when no other
// thread uses the library. A thread that uses the library again afterwards gets a new state.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> g(r.m);
  r.epoch.fetch_add(1, std::memory_order_release);
  r.idle.clear();
  r.all.clear();
  r.table.reset();
}

}  // namespace numkit

#endif
