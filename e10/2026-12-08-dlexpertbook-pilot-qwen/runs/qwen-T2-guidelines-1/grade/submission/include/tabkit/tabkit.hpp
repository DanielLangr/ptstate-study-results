// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The library keeps a scratch state per thread and one global table. The library owns both:
//
// - the table is created at the first use (global_init() does it eagerly), released only by
//   global_fini(); at most one exists at any time;
// - the state of a thread is created at the first compute() in the thread (thread_init() does it
//   eagerly), kept in a registry, reused by every later call of the thread, and released by
//   global_fini() or when the thread ends.
//
// Programs of both kinds work:
//
// - without per-thread calls: global_init() in main, compute() from any thread, global_fini() at the
//   end of main (omitted when its precondition does not hold);
// - with per-thread calls, as described in README.md, also in threads that are initialized already:
//   thread_init() and thread_fini() stay in the interface and are safe to repeat.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The registry: keeps every state reachable from the library, so one thread (global_fini()) can
// release the states of all threads, including those of runtime workers that never end.
// why "new" and never deleted: the destructor of the per-thread Owner below may run when a thread
// ends, also during the static destruction at process exit; a registry with static storage would be
// destroyed before such a hook runs (L5).
struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why: std::atomics of trivial types have no destructor, so these are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};           // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by global_fini()

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g. when the library is used from a static destructor after main. A trivial type
// with constant initialization has no initialization code on access (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread ends. This only saves memory early; nothing that must
// happen depends on it, because the workers of a runtime may end during process exit or never (L4).
// It holds no pointer the library needs: the state stays reachable from the registry meanwhile.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by global_fini(),
    // and its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The global table, created at first use under the lock, not in an exported per-thread function and
// not in an OpenMP construct (L6). Released only by global_fini(); the next use creates a new one.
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

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
// The state is created at the first use in the thread and reused by every later call; a thread is
// the only user of its state.
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // First use in this thread, or first use after a global_fini().
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread end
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

// Builds the global table if it does not exist yet. Call once, in main, before any other function of
// the library; a later call is harmless.
inline void global_init() { (void)detail::ensure_table(); }

// Optional process-level finalization. Releases the states of all threads and the global table.
// Precondition: no other thread is inside the library, now or until global_fini() returns; the
//   library cannot check this. Typically called at the end of main, after all threads that used the
//   library have been joined or are idle workers of a runtime. A program that cannot show this does
//   not call global_fini(); nothing is then lost: the states stay reachable from the registry until
//   the process ends.
// The library can be used again after the call: the table and the states are created at the first
//   use.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point at the released states; the
  // counter makes them create new ones on the next use, which keeps the library usable afterwards.
  // It does not make global_fini() safe while another thread is inside the library (see the
  // precondition above).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Builds the scratch state of the calling thread. Not required: compute() creates the state at the
// first use. Idempotent: a thread that is initialized already keeps its state and loses nothing
// (L6), which is what makes the programs that call this in every thread of every parallel region,
// primary thread included, work.
inline void thread_init() { (void)detail::own_state(); }

// No-op, kept for the programs that call it (L6): the state of a thread is reusable data, the thread
// may call compute() again later without a thread_init(), and the state is released by global_fini()
// or when the thread ends. Calling it in a thread that is initialized already is therefore harmless.
inline void thread_fini() {}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. Callable
// from any thread, also concurrently, with or without the per-thread calls.
inline long compute(long x) { return detail::compute_with(&detail::own_state(), &detail::ensure_table(), x); }

}  // namespace tabkit

#endif
