// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns the state of blib, so that its users never call blib and work with threads of any origin
// (OpenMP, std::thread, pools), not only threads of one OpenMP team:
//  - the per-thread temporary arrays of blib are managed through its explicit-state interface
//    (b_temp_alloc/b_temp_free/b_compute_with; L1) and kept in a registry, so one thread can release the
//    arrays of all threads (L2);
//  - the global table of blib is built at first use by whichever thread comes first, under a lock, never in
//    an OpenMP construct (L6), and released only by a_finalize(), so that it exists during every
//    computation of every thread;
//  - a_init_thread()/a_finalize_thread() are thin idempotent wrappers (L6): no OpenMP worksharing
//    construct, so they cannot deadlock or build the table once per thread.
//
// The management is the one of skills/ptstate-library/mylib.cpp; the "why" comments are kept.
#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace {

// blib's explicit-state interface: arrays may be built and released in any thread.
void* new_state() { return b_temp_alloc(); }
void delete_state(void* s) { b_temp_free(s); }

// why std::atomic of a trivial type has no destructor: these are valid for the whole life of the process,
// also during static destruction and in threads that end late (L5).
std::atomic<long> generation{0};          // incremented by a_finalize()
std::atomic<bool> table_ready{false};     // the table of blib exists in the current generation

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table of blib
  std::unordered_set<void*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  void* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access (L9)

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by a_finalize(), and its
    // address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete_state(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The table of blib is built once, at first use, by whichever thread comes first, under the lock of the
// registry. Not in an OpenMP construct (L6): the threads that call it are threads of any origin, and they
// do not reach it as one team. It is released only by a_finalize(), never by a per-thread function, so that
// the table exists during every computation of every thread.
void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (!table_ready.load(std::memory_order_relaxed)) {
    b_table_init();
    table_ready.store(true, std::memory_order_release);
  }
}

// The temporary array of the calling thread, built at the first use in the thread. Fast path: one atomic
// load and one thread-local read, no lock. Idempotent: a second call in an initialized thread reuses the
// array instead of replacing it (b_thread_init() of blib would leak it).
void* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after a_finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    void* s = new_state();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

// Releases the array of the calling thread, if it has one. Idempotent, and safe when a_finalize() has
// already released it: the state is then no longer in the registry and is not freed a second time.
void release_own_state() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    delete_state(slot.state);
  slot.state = nullptr;
}

}  // namespace

extern "C" {

// In every thread, before its first a_compute(). Idempotent: a repeated call in an initialized thread
// (the primary thread of a team is initialized before the region and again at its start) is a no-op
// except for keeping the table and the array of the thread alive. No OpenMP construct (L6).
void a_init_thread() {
  ensure_table();
  own_state();
}

// In every thread, when it no longer uses alib. Releases the array of the thread, so that it cannot reach
// the next thread or parallel region of a reused OS thread. Idempotent (L6). It does not touch the table
// of blib: other threads may still compute.
void a_finalize_thread() { release_own_state(); }

// 2 * x + 1, computed with blib on the temporary array of the calling thread.
long a_compute(long x) {
  ensure_table();
  return b_compute_with(x, own_state());
}

// Once, at the end of the program. Releases the arrays of ALL threads and the table of blib.
// Precondition: no other thread is inside alib, now or until a_finalize() returns; the library cannot
// check this (P3). All threads that used alib are joined, or are idle workers of a runtime.
// Optional where the states are only memory: without the call they are left. The library can be used
// again afterwards (the table and the arrays are rebuilt at the first use). Idempotent.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* s : r.states) delete_state(s);
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // a_finalize() safe while another thread is inside the library (L3).
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}  // extern "C"
