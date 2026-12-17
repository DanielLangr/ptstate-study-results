// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is owned by the library: it is created at the first compute() in the
// thread, kept in a registry, and released when the thread exits, by thread_fini(), or by global_fini().
// No per-thread call is needed; thread_init() and thread_fini() remain for existing programs.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Atomics of trivial type have no destructor: valid during static destruction and in late-ending threads.
inline std::atomic<Table*> table{nullptr};  // created at first use, released only by global_fini()
inline std::atomic<long> generation{0};     // incremented by global_fini()

// Never deleted: threads may end after static objects have been destroyed.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial slot with constant initialization: usable at any time in the thread.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the calling thread (if it is still registered of the current generation).
inline void release_own() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  {
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by global_fini(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
  }
  slot.state = nullptr;
}

// Releases memory early when the OS thread exits; nothing depends on it.
struct Owner {
  ~Owner() { release_own(); }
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

// Builds the global table (idempotent). Call in main before use; also happens lazily at first compute().
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of all threads. Call at the end of main, when no other thread is
// inside the library. The library can be used again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional and idempotent: makes sure the calling thread has its state.
inline void thread_init() { detail::own_state(); }

// Optional and idempotent: releases the state of the calling thread early; a later compute() creates a new one.
inline void thread_fini() { detail::release_own(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::own_state();
  return detail::compute_with(s, detail::ensure_table(), x);
}

}  // namespace tabkit

#endif
