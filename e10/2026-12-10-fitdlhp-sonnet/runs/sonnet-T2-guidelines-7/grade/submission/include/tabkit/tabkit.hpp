// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of each thread is owned by the library: it is created at the first compute() in a
// thread, kept in a registry, and released at thread exit, by thread_fini(), or by global_fini(). Programs
// need only global_init(), compute(), and global_fini(); thread_init() and thread_fini() remain for
// existing programs and are optional and idempotent.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Atomics of trivial type have no destructor: valid during static destruction and in late-ending threads.
inline std::atomic<long> generation{0};  // incremented by global_fini()
inline std::atomic<Table*> table{nullptr};  // created at first use, released by global_fini()

// Never deleted: thread-exit hooks may run after static destruction.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial slot with constant initialization: no init code on access, usable late in thread exit.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of an exiting thread early. Nothing depends on it running.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by global_fini(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;
  }
};

// Caller holds the registry lock.
inline Table* ensure_table_locked() {
  Table* t = table.load(std::memory_order_relaxed);
  if (t == nullptr) {
    t = new Table;
    table.store(t, std::memory_order_release);
  }
  return t;
}

inline Table* ensure_table() {
  Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = ensure_table_locked();
  }
  return t;
}

// The state of the calling thread; created on first use (or first use after global_fini()).
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    State* s = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// Builds the global table. Optional: the table is also built at first use. Idempotent.
inline void global_init() {
  std::lock_guard<std::mutex> lock(detail::registry().m);
  detail::ensure_table_locked();
}

// Releases the global table and the states of all threads. Optional for memory, but call it once at the end
// of main. Precondition: no other thread is inside the library until it returns. The library is usable
// again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional and idempotent: makes sure the calling thread has its state.
inline void thread_init() { (void)detail::own_state(); }

// Optional and idempotent: releases the state of the calling thread, if any; a later compute() creates a new
// one.
inline void thread_fini() {
  if (detail::slot.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (detail::slot.gen == detail::generation.load(std::memory_order_acquire) &&
      r.states.erase(detail::slot.state) != 0)
    delete detail::slot.state;
  detail::slot.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::ensure_table(), x); }

}  // namespace tabkit

#endif
