// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is owned by the library: it is created at the first use of the library
// in the thread, kept in a registry, and released by global_fini() or when the OS thread exits. Programs
// therefore do not need the per-thread calls at all; the calls still work, and they are idempotent.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// why: std::atomic of a trivial type has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};             // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr};    // created by global_init() or at first use, released
                                                    // only by global_fini()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the program have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // never destroyed (L5)
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access
                                               // (L9)

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4). It holds no pointer that the
// library needs; the slot is its only source of truth.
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

// Creates the global table at the first use, under the lock of the registry.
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

// The state of the calling thread, created at the first use in the thread. Fast path: one atomic load and
// one thread-local read, no lock.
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

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library. The table is
// created at the first use anyway, so the call is not strictly required, and calling it again is a no-op.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of ALL threads, including those of pool threads that the
// program cannot reach and that never end.
// The call is optional: without it nothing is lost; the states stay reachable from the library until the
// process ends, because a state is only memory.
// Precondition: no other thread is inside the library, now or until global_fini() returns. The library
// cannot check this. Typically called at the end of main, after all threads that use the library have
// been joined or are idle workers of a pool. A program that loaded the shared library with dlopen calls
// it before dlclose.
// The library can be used again after the call.
// The states of threads that are still running when the process exits are intentionally left.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // global_fini() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Prepares the scratch state of the calling thread. Idempotent: a call in a thread that has a state
// already does nothing, so it may be called in every thread of every parallel region, also in a thread
// that is initialized already. Calling it is not required: the state is created at the first use anyway.
inline void thread_init() { (void)detail::own_state(); }

// Releases the scratch state of the calling thread, if any; a state is created at the next use. Calling
// it more than once, or in a thread without a state, does nothing. It is not required: the state is
// released by global_fini() and when the OS thread exits.
inline void thread_fini() {
  if (detail::slot.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  // The generation check as in Owner: the state may have been released by global_fini() already.
  if (detail::slot.gen == detail::generation.load(std::memory_order_acquire) &&
      r.states.erase(detail::slot.state) != 0)
    delete detail::slot.state;
  detail::slot.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(&detail::own_state(), detail::ensure_table(), x); }

}  // namespace tabkit

#endif
