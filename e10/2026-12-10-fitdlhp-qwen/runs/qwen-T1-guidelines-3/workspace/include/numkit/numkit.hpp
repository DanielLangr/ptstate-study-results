// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface with hidden state: the library provides the global table and a scratch state for the calling
// thread. The table is created at first use and shared by all threads; a state is created at the first
// use in the thread, and the library owns and releases both. It returns the same value as
// compute(State&, const Table&, long).
// It can be called from any thread (OpenMP, std::thread, pthreads, a pool); the program makes no
// per-thread calls.
inline long compute(long x);

// Releases what the library holds: the global table and the scratch states of all threads.
// Precondition: no other thread is inside the library, now or until shutdown() returns (the library
// cannot check this). Call it once at the end of main, after the threads that use the library have been
// joined or are idle workers of a pool, and, for the shared library, before a dlclose.
// Without the call nothing is lost: the table and the states stay reachable from the library until the
// process ends, because they are only memory. The library can be used again after the call; a new table
// and new states are created at first use.
inline void shutdown();

namespace detail {

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may release their state, and run the destructor of Owner,
// after the static objects of the library have been destroyed (L5). The mutex also protects the
// creation and release of the table.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a counter: shutdown() releases the states, but the slots of the other threads still point to them;
// the counter tells those threads to create new ones, which keeps the library usable again and never
// lets a slot name a released state. (L3) It does NOT make shutdown() safe while another thread is
// inside the library.
inline std::atomic<long> generation{0};

// Global table, read by all threads: created at first use under the registry lock, released only by
// shutdown(). why an atomic that is never destroyed at process exit: it is read on every call and must
// outlive static destruction (L5). At most one table exists at a time.
inline std::atomic<const Table*> table{nullptr};

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2). why a trivial
// type with constant initialization: no initialization code on access (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by shutdown(), and
    // its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The global table, created at first use. Fast path: one atomic load, no lock.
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

// The scratch state of the calling thread. Fast path: one atomic load and one thread-local read, no
// lock.
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after shutdown()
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

}  // namespace detail

// Hidden-state interface, on top of the explicit-state computation: the library supplies the table and
// the scratch state of the calling thread.
inline long compute(long x) {
  const Table& t = detail::ensure_table();
  State& s = detail::own_state();
  return detail::compute_with(&s, &t, x);
}

inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // shutdown() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
