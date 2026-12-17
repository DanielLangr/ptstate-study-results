// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Every thread of any origin (OpenMP, std::thread, pthreads, a pool, a task-based runtime) may call
// compute() directly: the library creates the scratch state of the calling thread at the first use in the
// thread, keeps it in a registry, and releases it when the OS thread exits or when global_fini() is
// called. thread_init() and thread_fini() keep their former meaning for programs that still make the
// per-thread calls: thread_init() is a no-op in a thread that has a state already, and thread_fini()
// releases the state of the calling thread.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The global table. why the atomic pointer: it is valid for the whole life of the process, also during
// static destruction and in threads that end late; it is read on every compute() (L5).
inline std::atomic<const Table*> table{nullptr};

// Why a registry: every state stays reachable from the library, so one call (global_fini()) can release
// the states of all threads, including the states of pool threads that never end (L2, L4).
// Why "new" and never deleted: worker threads may end, and run the thread-exit hooks, after the static
// objects of the process have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // allocated, never deleted: L5
  return *r;
}

// The generation: incremented by global_fini(). The slots of the other threads still point at the
// released states; the counter tells them to create new ones, which makes the library usable again after
// global_fini() and from static destructors after main. It does NOT make global_fini() safe while another
// thread is inside the library (L3).
inline std::atomic<long> generation{0};

// Why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2, L5).
// Constant initialization: no initialization code on first access (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot{nullptr, 0};

// Why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // Why the generation check: a state of an earlier generation has been released by global_fini() or
    // by thread_fini(), and its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // First use in this thread, or first use after the last global_fini() or thread_fini().
    thread_local Owner owner;  // constructed once per thread, destroyed at thread exit (L4)
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

// The global table, created at first use. Why under the lock and here, not in an exported function: the
// exported functions must be callable from threads that form no team (L6).
inline const Table& ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;  // allocated, released only by global_fini() (L5)
      table.store(t, std::memory_order_release);
    }
  }
  return *t;
}

}  // namespace detail

// Builds the global table, if it does not exist. Call once, in main, before any other function of the
// library; compute() creates the table at first use, so the call is not strictly required.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of all threads, also of threads that are still alive.
// Precondition: no other thread is inside the library, now or until global_fini() returns; the library
// cannot check this. Typically called at the end of main, after all threads that use the library have
// been joined or are idle workers of a pool. Without the call nothing is lost: the states stay reachable
// from the library until the process ends, and a State is only memory. The library can be used again
// after the call. The states of threads that are still running when the process exits are intentionally
// left. A program that loaded the shared library with dlopen calls this before dlclose.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // Bump the generation before releasing the table: the slots of the other threads point at the released
  // states, and the counter tells them to create new ones (see generation).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Makes sure the calling thread has a scratch state; a thread that has one already is not initialized
// again. No OpenMP construct and no global initialization inside (L6).
inline void thread_init() { detail::own_state(); }

// Releases the scratch state of the calling thread. In a thread without a state, a no-op. A later
// compute() in the thread creates a new state. No OpenMP construct and no global finalization inside
// (L6).
inline void thread_fini() {
  if (detail::slot.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  // The generation check: global_fini() may have released the state already, and its address may belong
  // to a newer state of another thread by now.
  if (detail::slot.gen != detail::generation.load(std::memory_order_acquire) ||
      r.states.erase(detail::slot.state) == 0)
    return;
  delete detail::slot.state;
  detail::slot.state = nullptr;  // a later use in this thread creates a new state
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. May be called
// from any thread, with or without thread_init().
inline long compute(long x) { return detail::compute_with(&detail::own_state(), &detail::ensure_table(), x); }

}  // namespace tabkit

#endif
