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
// process, also during static destruction and in threads that end late.
inline std::atomic<long> generation{0};             // incremented by shutdown()
inline std::atomic<const Table*> table{nullptr};    // created at first use, released only by shutdown()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end.
// why "new" and never deleted: threads may end, and run the destructor of Owner, after the static objects
// of the program have been destroyed; a static registry would be gone by then.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // never destroyed: threads may reach it after static destruction
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main.
// why a trivial type with constant initialization: no initialization code on access.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never.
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

// Interface with hidden state: the library provides the table and the scratch state of the calling thread.
// The state is created at the first use in the thread, is owned by the library, and is released when the
// thread exits or by shutdown(); no per-thread calls are needed. It may be called from threads of any
// origin. The table is created at the first use and released by shutdown().
inline long compute(long x) { return compute(detail::own_state(), detail::ensure_table(), x); }

// Releases what the library holds: the states of all threads and the table.
// Precondition: no other thread is inside the library, now or until shutdown() returns. The library cannot
// check this; a call that violates it makes those threads use released state. A program calls it once, at
// the end of main, when all its threads that use the library have been joined or are idle workers of a
// pool; a program that loaded the shared library with dlopen calls it before dlclose.
// Without the call nothing is lost: the states stay reachable from the library until the process ends.
// This holds because a State is only memory and releasing it has no external effect, so the call is
// optional. The library can be used again after the call: the next use creates new states and a new
// table. The states of threads that are still running when the process exits are intentionally left.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // shutdown() safe while another thread is inside the library.
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
