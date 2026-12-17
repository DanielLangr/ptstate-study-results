// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created at the first compute() in that thread, so a program needs only
// global_init(), compute(), and global_fini(). thread_init() and thread_fini() remain for existing programs.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;                    // protects states and the creation and release of the table
  std::unordered_set<State*> states;  // every live state, so that global_fini() can release all of them
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<Table*> table{nullptr};
inline std::atomic<long> generation{0};  // incremented by global_fini(); invalidates all slots

// Trivial slot with constant initialization: usable at any time, no thread-exit dependency (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

inline void release_own() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // A state of an older generation was released by global_fini(); its address may be reused.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    delete slot.state;
  slot.state = nullptr;
}

// Releases memory early when the thread exits; nothing depends on it (L4).
struct Owner {
  ~Owner() { release_own(); }
};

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

// Builds the global table. Call once, in main, before any other function of the library. A second call
// while the table exists does nothing.
inline void global_init() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (detail::table.load(std::memory_order_relaxed) == nullptr)
    detail::table.store(new Table, std::memory_order_release);
}

// Releases the global table and the scratch states of all threads. Call once, at the end of main, when no
// other thread is inside the library. Optional for memory; the library can be used again after global_init().
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional and idempotent: makes sure the calling thread has a scratch state.
inline void thread_init() { (void)detail::own_state(); }

// Optional: releases the scratch state of the calling thread; a later compute() creates a new one.
inline void thread_fini() { detail::release_own(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::table, x); }

}  // namespace tabkit

#endif
