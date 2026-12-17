// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Hidden state (guidelines L2-L5). The registry keeps every library-owned state reachable, so that
// shutdown() can release the states of all threads. It is never destroyed: threads may end after static
// destruction. The atomics are trivial and stay valid for the whole life of the process.
inline std::atomic<long> generation{0};           // incremented by shutdown()
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by shutdown()

struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Slot of trivial type with constant initialization: usable at any time, also late in thread exit.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Only releases memory early at thread exit; nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation has been released by shutdown(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;
  }
};

inline const Table& ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table.store(t, std::memory_order_release);
    }
  }
  return *t;
}

// State of the calling thread, created at first use in the thread (or first use after shutdown()).
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

}  // namespace detail

// Interface without arguments: the library provides the table and the scratch state of the calling thread.
inline long compute(long x) {
  State& s = detail::own_state();
  return detail::compute_with(&s, &detail::ensure_table(), x);
}

// Releases what the library holds: the states of all threads and the table. Optional: without the call
// only memory stays until the process ends. Precondition: no other thread is inside the library, now or
// until the call returns. The library can be used again afterwards. States of threads that are still
// running at process exit are left on purpose.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
