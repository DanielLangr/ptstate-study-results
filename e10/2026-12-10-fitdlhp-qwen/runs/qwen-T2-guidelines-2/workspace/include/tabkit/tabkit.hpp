// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// why a registry: every state stays reachable from the library, so one call (global_fini) can release the
// states of ALL threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: threads may run, and run the destructors of their thread_local objects,
// after the static objects of the program have been destroyed; a registry that is never destroyed keeps
// such calls safe (L5).
struct Registry {
  std::mutex m;  // protects the states and the release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a generation counter: the slots of the other threads still point to the states that global_fini has
// released; the counter tells them to create new ones, which makes the library usable again after the
// finalization. It does not make global_fini safe while another thread is inside the library (L3).
inline std::atomic<long> generation{0};

// The global table: created at first use under the lock, released by global_fini.
inline std::atomic<Table*> table{nullptr};

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g. when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
// Constant initialization of a trivial type: no initialization code on the first access in a thread (L9).
inline thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by global_fini, and its
    // address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The state of the calling thread. The library creates it at the first use in the thread and owns it
// (L2); threads of any origin need no per-thread calls. Fast path: one thread-local read and one atomic
// load, no lock.
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after global_fini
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

// The global table, created at first use, not in a per-thread function (L6).
inline Table& ensure_table() {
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

// Releases the state of the calling thread, if any, exactly once.
inline void release_slot() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    delete slot.state;
  slot = {nullptr, 0};
}

}  // namespace detail

// ---- interface with explicit state (L1) --------------------------------------------------------------
// Works with threads of any origin: the caller decides where the states live and when they are released.
// A state must not be used by two threads at the same time.
inline State* state_create() { return new State; }
inline void state_release(State* s) { delete s; }
inline long compute(State& s, long x) { return detail::compute_with(&s, &detail::ensure_table(), x); }

// ---- the same functions with hidden state (L2) -------------------------------------------------------
// The per-thread state is created at the first use in a thread, kept in a registry, and released when the
// thread exits and by global_fini, so the per-thread calls below are optional: a program that calls only
// global_init, compute, and global_fini works with threads of any origin.

// Builds the global table. Call once, in main, before any other function of the library. The table is
// also created on the first use, and a call when a table exists does nothing, so at most one table
// exists at any time.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of all threads. Call once, at the end of main.
// Precondition: no other thread is inside the library now or until global_fini returns; the library
// cannot check this. Typically called after all threads that use the library have been joined, or the
// workers of a pool are idle. Without the call nothing is lost: the states stay reachable from the
// library until the process ends, because a State is only memory. The library can be used again after
// the call, which builds a new table and new states. The states of threads that are still running when
// the process exits are intentionally left.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // The slots of the other threads still point to the released states; the new generation tells them to
  // create new ones on their next use.
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Builds the scratch state of the calling thread; it does nothing when the thread already has one, so a
// call from an initialized thread -- for instance the primary thread of every parallel region -- loses
// no state (L6). No global initialization happens here, and it contains no OpenMP construct.
inline void thread_init() { detail::own_state(); }

// Releases the scratch state of the calling thread. Call when the thread no longer uses the library. It
// does nothing when the thread has no state, and a later use in the thread builds a new state.
inline void thread_fini() { detail::release_slot(); }

// 2 * x + 1, computed with the scratch state of the calling thread (built on its first use) and the
// global table (built on its first use).
inline long compute(long x) { return detail::compute_with(&detail::own_state(), &detail::ensure_table(), x); }

}  // namespace tabkit

#endif
