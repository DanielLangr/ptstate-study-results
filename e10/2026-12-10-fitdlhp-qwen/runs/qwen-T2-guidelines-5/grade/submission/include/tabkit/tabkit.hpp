// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is owned by the library: it is created at the first use of the thread
// (or by thread_init()), kept in a registry, and released when the thread exits or by global_fini().
// Programs therefore need no per-thread calls: global_init() in main, compute() from any thread, and
// global_fini() at the end of main is enough. Programs that do call thread_init() and thread_fini()
// keep working: both functions are idempotent, so a repeated call in an already initialized thread
// (for example the primary thread of every OpenMP region) builds no second state.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why std::atomic of a trivial type has no destructor, so these are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<Table*> table{nullptr};  // created at first use, released only by global_fini()
inline std::atomic<long> generation{0};     // incremented by global_fini()

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by global_fini(), and
    // its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The global table, created at first use under the registry lock; the fast path takes no lock.
inline const Table& ensure_table() {
  Table* t = table.load(std::memory_order_acquire);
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

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock. Only
// the owning thread ever writes its slot, so no other lock is needed here.
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after global_fini()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

// Releases the state of the calling thread, if the thread still owns one of the current generation.
// The registry lock must be held.
inline void release_slot_locked(Registry& r) {
  // why the generation check: after global_fini(), slot.state may be dangling, and its address may
  // belong to a newer state of another thread by now; the check keeps the erase from claiming that one.
  if (slot.state != nullptr && slot.gen == generation.load(std::memory_order_acquire) &&
      r.states.erase(slot.state) != 0)
    delete slot.state;
  slot.state = nullptr;  // a later use in this thread creates a new state
}

}  // namespace detail

// ---- interface with an explicit state ----------------------------------------------------------------
// Works with threads of any origin. The caller decides where the states live and when they are
// released. A State must not be used by two threads at the same time.
inline State* state_create() { return new State; }
inline void state_release(State* s) { delete s; }
inline long compute(State& s, long x) { return detail::compute_with(&s, &detail::ensure_table(), x); }

// ---- library-owned state: no per-thread calls are needed ----------------------------------------------

// Builds the global table. Call before any other function of the library that uses the table. The table
// is built at most once: a call while a table exists does nothing. The table is read by every thread and
// is released by global_fini().
inline void global_init() {
  std::lock_guard<std::mutex> lock(detail::registry().m);
  if (detail::table.load(std::memory_order_relaxed) == nullptr)
    detail::table.store(new Table, std::memory_order_release);
}

// Builds the scratch state of the calling thread. Idempotent: a thread that already has a state of the
// current generation is left as it is, and no second state is built. A thread that calls compute() works
// without this call: the state is created at the first use and released when the thread exits or by
// global_fini().
inline void thread_init() { detail::own_state(); }

// Releases the scratch state of the calling thread. Idempotent: a thread without a state is left as it
// is. A later use in this thread creates a new state.
inline void thread_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  detail::release_slot_locked(r);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return compute(detail::own_state(), x); }

// Releases the scratch states of all threads and the global table.
// Precondition: no other thread is inside the library, now or until global_fini() returns. The library
// cannot check this. Typically called at the end of main, after all threads that use the library have
// been joined or are idle workers of a pool.
// Without the call nothing is lost: the states stay reachable from the library until the process ends.
// This holds because a State is only memory.
// The library can be used again after the call; the states of threads that are still running when the
// process exits are intentionally left.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // global_fini() safe while another thread is inside the library (see the precondition).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace tabkit

#endif
