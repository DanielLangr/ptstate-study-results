// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Hidden state. Everything with a destructor that threads may reach is allocated with new and never
// deleted; shutdown() releases the contents. Atomics and the slot are trivial, so they stay usable during
// static destruction and in late-ending threads.
inline std::atomic<long> generation{0};                  // incremented by shutdown()
inline std::atomic<const Table*> global_table{nullptr};  // created at first use, released by shutdown()

struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the thread exits; nothing depends on it (shutdown() releases it too).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by shutdown(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;
  }
};

inline const Table& ensure_table() {
  const Table* t = global_table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = global_table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      global_table.store(t, std::memory_order_release);
    }
  }
  return *t;
}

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

// Uses the library's table and the scratch state of the calling thread, both created at first use. No
// per-thread calls are needed, from threads of any kind.
inline long compute(long x) {
  State& s = detail::own_state();
  return detail::compute_with(&s, &detail::ensure_table(), x);
}

// Releases the table and the states of all threads. Optional: without it the memory is reclaimed at process
// end (states of threads still running then are left on purpose). Precondition: no other thread is inside
// the library, now or until it returns. Call it before dlclose. The library is usable again afterwards.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::global_table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
