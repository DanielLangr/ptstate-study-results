// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created at the first compute() in that thread, owned by the library,
// and released at thread exit or by global_fini(). thread_init() and thread_fini() are optional.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Never destroyed: threads may end, and run the destructor of Owner, after static destruction.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<long> generation{0};  // incremented by global_fini()
inline std::atomic<Table*> table{nullptr};

// Trivial slot with constant initialization: usable at any time, also late in thread exit.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases a state of the current generation; a state of an earlier generation is gone already, and its
// address may belong to another state now. Caller holds the lock.
inline void release_own_locked(Registry& r) {
  if (slot.state != nullptr && slot.gen == generation.load(std::memory_order_acquire) &&
      r.states.erase(slot.state) != 0)
    delete slot.state;
  slot.state = nullptr;
}

// Releases the state early when the thread exits; nothing depends on it.
struct Owner {
  ~Owner() {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    release_own_locked(r);
  }
};

inline Table* ensure_table() {
  Table* t = table.load(std::memory_order_acquire);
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

// Builds the global table. Call once, in main, before any other function of the library. Idempotent.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the scratch states of all threads. Call once, at the end of main, when no
// other thread is inside the library. The library can be used again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional: makes sure the calling thread has a scratch state. Idempotent.
inline void thread_init() { detail::own_state(); }

// Optional: releases the scratch state of the calling thread early; a later compute() creates a new one.
inline void thread_fini() {
  if (detail::slot.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  detail::release_own_locked(r);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::ensure_table(), x); }

}  // namespace tabkit

#endif
