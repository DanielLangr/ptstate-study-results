// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is owned by the library: it is built at the first use of the thread,
// reused by the thread afterwards, and released when the thread ends or by global_fini(). compute() may
// therefore be called from any thread, with or without the per-thread calls.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// why: std::atomic of a trivial type has no destructor, so they are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};          // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr}; // built at first use, released by global_fini()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool workers that never end (L2, L4).
// why "new" and never deleted: a worker may end, and run the destructor of Owner, after the static
// objects of the program have been destroyed (L5); a registry with static storage would then be used
// destroyed.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2). A trivial
// type with constant initialization (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot{nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never (L4). It holds no pointer the
// library needs (L2).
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

// The state of the calling thread; builds it at the first use of the thread, and again after
// global_fini(). Fast path: one atomic load and one thread-local read, no lock.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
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

// The table; built at first use under the lock, so it is built once even if the first uses come from
// several threads, and rebuilt after global_fini() released it (L6: not in an OpenMP construct, not in
// an exported per-thread function).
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

}  // namespace detail

// Builds the global table. New programs call it once, in main, before their first use; existing
// programs call it as in README.md. It is idempotent, and the table is also built at first use, so a
// compute() never fails for the lack of a table.
inline void global_init() { (void)detail::ensure_table(); }

// Releases the global table and the states of all threads.
// Precondition: no other thread is inside the library, now or until this call returns. The library
// cannot check this. Call it at the end of main, when every thread that used the library has been
// joined or is an idle worker of a runtime. A program that cannot guarantee this does not call it:
// every state stays reachable from the library and is not lost, and the states of threads that are
// still running when the process ends are intentionally left.
// The library can be used again after the call: the table is built at first use, and a thread builds a
// new state for itself.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to build new states, which makes the library usable again. It does NOT make
  // global_fini() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Builds the state of the calling thread only if the thread has none, and does nothing when the thread
// is initialized already (L6), so a program may call it in every thread of every parallel region, also
// in the primary thread. It has no OpenMP construct and performs no global initialization (L6).
inline void thread_init() { (void)detail::own_state(); }

// A no-op (L6): the state is reusable data, released by the Owner of the thread at thread exit and by
// global_fini(). Releasing it here would lose it in a thread that uses the library again, e.g., the
// primary thread of a parallel region that is initialized already.
inline void thread_fini() {}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. May be called
// from any thread, also concurrently, with or without the per-thread calls.
inline long compute(long x) {
  State* s = detail::own_state();
  const Table& t = detail::ensure_table();
  return detail::compute_with(s, &t, x);
}

}  // namespace tabkit

#endif
