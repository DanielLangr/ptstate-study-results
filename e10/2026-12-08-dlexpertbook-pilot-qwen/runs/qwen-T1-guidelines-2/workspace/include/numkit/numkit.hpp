// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface with hidden state: the library provides the table and the scratch state of the calling thread.
// The state is created at the first use in the thread, is reused for the later calls of the thread, and
// is released when the OS thread ends or by host_main_end(). It may be called concurrently from threads
// of any origin (OpenMP, std::thread, std::async, POSIX threads, pools).
inline long compute(long x);

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() {}
inline void host_thread_end() {}

// Releases the states of all threads and the table, also of threads that never end (workers of a pool).
// Precondition: no other thread is inside the library, now or until host_main_end() returns. The library
// cannot check this. The library can be used again after the call; the table and the states are built
// again at the next use. A program that cannot guarantee the precondition does not call it.
inline void host_main_end();

namespace detail {

// Management of the table and the states of the hidden-state interface. Each element has a "why".

// why: std::atomic of a trivial type has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by host_main_end()
inline std::atomic<long> generation{0};           // incremented by host_main_end()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the program have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // never deleted
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
// why a trivial type with constant initialization: no initialization code runs when the thread starts (L9).
struct Slot {
  State* state;
  long gen;
};
inline Slot& slot() {
  static thread_local Slot s{nullptr, 0};
  return s;
}

// why: releases the state when the OS thread exits. This only saves memory early and destroys the state
// of a thread that has ended; nothing else depends on it, because threads of a runtime may end during
// process exit or never (L4).
struct Owner {
  ~Owner() {
    Slot& s = slot();
    if (s.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by host_main_end(),
    // and its address may belong to a newer state of another thread by now.
    if (s.gen == generation.load(std::memory_order_acquire) && r.states.erase(s.state) != 0)
      delete s.state;
    s.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The global table. Created at first use under the lock, not in a per-thread function (L6).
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
  Slot& s = slot();
  if (s.state == nullptr || s.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after host_main_end()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    State* p = new State;
    r.states.insert(p);
    s = {p, generation.load(std::memory_order_acquire)};
  }
  return *s.state;
}

}  // namespace detail

inline long compute(long x) {
  State& state = detail::own_state();
  const Table& table = detail::ensure_table();
  return compute(state, table, x);
}

inline void host_main_end() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // host_main_end() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
