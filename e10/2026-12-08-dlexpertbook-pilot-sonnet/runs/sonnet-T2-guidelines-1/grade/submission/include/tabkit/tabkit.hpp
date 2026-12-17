// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The library owns its per-thread states: a thread gets its state at its first compute(), the state is
// kept in a registry, released at thread exit, and all remaining states plus the table are released by
// global_fini(). No per-thread call is needed; thread_init() and thread_fini() remain for old programs.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Atomics of trivial type have no destructor: valid also during static destruction.
inline std::atomic<long> generation{0};          // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr};  // created at first use, released by global_fini()

// Never deleted: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects states and the creation/release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial slot with constant initialization: usable at any time, in any thread.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the OS thread exits. Nothing depends on it: global_fini() releases the rest.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    State* dead = nullptr;
    {
      std::lock_guard<std::mutex> lock(r.m);
      // A state of an earlier generation was released by global_fini().
      if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
        dead = slot.state;
    }
    delete dead;
    slot.state = nullptr;
  }
};

inline const Table* ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table.store(t, std::memory_order_release);
    }
  }
  return t;
}

inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// Builds the global table. Optional and idempotent; the table is also built at first use.
inline void global_init() { detail::ensure_table(); }

// Releases the states of all threads and the table. Optional. Precondition: no other thread is inside the
// library, now or until this returns. The library can be used again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Kept for old programs: idempotent, makes sure the calling thread has a state.
inline void thread_init() { detail::own_state(); }

// Kept for old programs: does nothing. The state is reused, and released at thread exit or by global_fini().
inline void thread_fini() {}

// 2 * x + 1, computed with the state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::own_state();
  return detail::compute_with(s, detail::ensure_table(), x);
}

}  // namespace tabkit

#endif
