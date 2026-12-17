// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is reusable data: the library creates it at the first use of the thread,
// keeps it in a registry of the library, and releases it when the thread exits or in global_fini(). The
// per-thread calls are therefore optional: a program may call only global_init() and global_fini() around
// the uses of compute() from threads of any origin (OpenMP, std::thread, pthreads, a pool, tasks).
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

// ---- interface with an explicit state ----------------------------------------------------------------
// A State is a scratch buffer: reusable data that must not be used by two threads at the same time. With
// this interface the caller owns the states and decides where they live; every function is callable from
// threads of any origin. The states are not released by global_fini().
inline State* state_create();       // from any thread
inline void state_release(State* s); // from any thread, not only from the creating one
inline long compute(State& s, long x);  // a State must not be used by two threads at the same time

// ---- the same kernel with the state of the calling thread --------------------------------------------
// The library creates the state at the first use of a thread and releases it when the thread exits or in
// global_fini(). No per-thread call is needed. thread_init() and thread_fini() stay for the programs that
// use them; they are idempotent, so a thread that is initialized already is not initialized again.
inline void global_init();          // builds the global table at the first use of the library
inline void thread_init();          // optional: gives the calling thread its scratch state
inline long compute(long x);        // 2 * x + 1, from any thread
inline void thread_fini();          // optional: releases the scratch state of the calling thread
inline void global_fini();          // releases the states of all threads and the table; optional

namespace detail {

// why: std::atomic of a trivial type has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by global_fini()
inline std::atomic<long> generation{0};           // incremented by global_fini()

// why a registry: every state that the library created stays reachable from the library, so one thread
// can release the states of all threads, including those of pool threads that the program cannot reach
// and that never end (L2, L4).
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

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2, L5).
struct Slot {
  State* state;
  long gen;
};
// A trivial type with constant initialization: no initialization code on access (L9).
inline thread_local Slot slot{nullptr, 0};

// Releases the state of the calling thread if it has one; a no-op if it does not. Used by thread_fini()
// and when the thread exits.
inline void release_own_state() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // why the generation check: a state of an earlier generation has been released by global_fini(), and
  // its address may belong to a newer state of another thread by now.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    delete slot.state;
  slot.state = nullptr;  // a later use in this thread creates a new state
}

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() { release_own_state(); }
};

// The global table, created at the first use under the lock (L6).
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

// The state of the calling thread, created at the first use of the thread or after global_fini(). Fast
// path: one atomic load and one thread-local read, no lock.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after global_fini()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    State* s = new State;
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// ---- explicit-state interface ------------------------------------------------------------------------

inline State* state_create() { return new State; }

inline void state_release(State* s) { delete s; }

inline long compute(State& s, long x) {
  const Table* t = detail::ensure_table();
  return detail::compute_with(&s, t, x);
}

// ---- hidden-state functions --------------------------------------------------------------------------

// Builds the global table if there is none. Call once, in main, before any other function of the library;
// a second call keeps the table that exists.
inline void global_init() { detail::ensure_table(); }

// Gives the calling thread its scratch state if it does not have one. Idempotent: a second call, in
// particular in the primary thread of a parallel region that is initialized already, keeps the state that
// exists, so the memory does not grow with the regions.
inline void thread_init() { detail::own_state(); }

// Releases the scratch state of the calling thread, if it has one. Idempotent: a second call does
// nothing. The library can be used again in the thread; a state is created at the next use.
inline void thread_fini() { detail::release_own_state(); }

// Releases the global table and the scratch state of every thread, including the threads of a pool that
// the program cannot reach and that never end. Optional: without the call the states are released when
// the threads exit and the rest is left until the process ends; nothing is lost, because a state is only
// memory. Precondition: no other thread is inside the library, now or until the call returns; the library
// cannot check this. The library can be used again after the call: the table and the states are created
// again at the first use.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // global_fini() safe while another thread is inside the library.
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table; the state is
// created at the first use of the thread and the table at the first use of the library. Call from any
// thread, with or without the per-thread calls.
inline long compute(long x) {
  State* s = detail::own_state();
  const Table* t = detail::ensure_table();
  return detail::compute_with(s, t, x);
}

}  // namespace tabkit

#endif
