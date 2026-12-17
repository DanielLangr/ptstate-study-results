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

// Interface with hidden state: the library provides the table and a scratch state of the calling thread,
// which it creates at the first use in the thread, owns, and releases when the thread exits or in
// shutdown(). It returns the same value as compute(state, table, x).
// Callable from threads of any origin (OpenMP, std::thread, pthreads, a pool); no per-thread calls are
// needed.
inline long compute(long x);

// Releases what the library holds: the states of all threads and the global table of the hidden-state
// interface.
// Precondition: no other thread is inside the library, now or until shutdown() returns. The library cannot
// check this. Typically called at the end of main, when no other thread is using the library, after all
// threads that use it have been joined or are idle workers of a pool; a program that loaded the shared
// library with dlopen calls it before dlclose.
// Without the call nothing is lost: the states and the table stay reachable from the library until the
// process ends, because they are only memory. The library can be used again after the call; the states of
// threads that are still running when the process exits are intentionally left.
// Where the program uses both the header and the shared library, each copy holds its own states and table;
// call this function (or numkit_shutdown) for each form.
inline void shutdown();

namespace detail {

// ---- state of compute(long x): a library-owned table and one state per thread ---------------------------

// The global table of the hidden-state interface: read-only after its construction, created at the first
// use, and at most one exists at any time.
// why an atomic pointer, not a static object: it is created at first use and released only in shutdown(),
// never during static destruction (L5).
inline std::atomic<const Table*> library_table{nullptr};

// why a generation counter: after shutdown(), the slots of the threads still point to the released states
// and the counter tells them to create new ones, which makes the library usable again (L3).
inline std::atomic<long> generation{0};

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: threads may run the destructor of Owner after the static objects of the
// library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // why a static pointer: no destructor, so nothing runs at exit (L5)
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
// Constant initialization of a trivial type: no initialization code on first access in a thread (L9).
inline thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by shutdown(), and its
    // address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

inline const Table& ensure_table() {
  const Table* t = library_table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);  // why a lock: the table is created at first use (L6)
    t = library_table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      library_table.store(t, std::memory_order_release);
    }
  }
  return *t;
}

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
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

inline long compute(long x) {
  const Table& t = detail::ensure_table();
  return compute(detail::own_state(), t, x);
}

inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::library_table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
