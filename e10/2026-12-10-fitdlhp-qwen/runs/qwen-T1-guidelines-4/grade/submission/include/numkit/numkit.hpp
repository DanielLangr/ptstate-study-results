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

namespace detail {

// why: std::atomic of a trivial type has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};             // incremented by shutdown()
inline std::atomic<const Table*> table{nullptr};    // created at first use, released only by shutdown()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the program have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access (L9)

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

// The global table, created at first use, at most one at any time.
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

// The scratch state of the calling thread, created at first use in the thread.
// Fast path: one atomic load and one thread-local read, no lock.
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

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// The same computation without explicit arguments: the library provides the global table and the scratch
// state of the calling thread. The states are created at first use in each thread and owned by the library;
// no per-thread calls are needed. Works with threads of any origin (OpenMP, std::thread, pthreads, pools).
inline long compute(long x) { return compute(detail::own_state(), detail::ensure_table(), x); }

// Releases what the library holds: the scratch states of all threads and the global table.
// Optional: without the call nothing is lost, because the states and the table are only memory; they stay
// reachable from the library until the process ends.
// Precondition: no other thread is inside the library, now or until shutdown() returns. The library cannot
// check this. A program calls it once, at the end of main, when no other thread is using the library; a
// program that loaded the shared library with dlopen calls it before dlclose.
// The library can be used again after the call: the table and the states are created again at first use.
// The states of threads that are still running when the process exits are intentionally left.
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
