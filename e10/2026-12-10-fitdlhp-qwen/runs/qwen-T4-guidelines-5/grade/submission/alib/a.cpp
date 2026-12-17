// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib is an adapter over the explicit-state interface of blib (P2): it owns one temporary array per
// OS thread, built with b_temp_alloc() and released with b_temp_free(), and computes with
// b_compute_with(). It never uses the convenience interface of blib (b_thread_init() and
// b_thread_free(), which keep the array in blib's own thread-local storage), so a program that also
// uses blib directly next to alib keeps working: the two layers manage different arrays of blib.
//
// The global table of blib is built at the first use of alib, by whichever thread comes first, under
// a lock, and is released by a_finalize(); at most one table exists at any time, as blib requires.
//
// The exported per-thread functions are idempotent and contain no OpenMP construct (L6): they work in
// threads of any origin (OpenMP teams, std::thread, pthreads, or pool workers), also in a program with
// no OpenMP, and also in a thread that is already initialized.

#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

// why a registry: every state stays reachable from alib, so a_finalize() can release the states of all
// threads, including those of workers that never end and never call a_finalize_thread() (L2, L4).
// why "new" and never deleted: the exit hooks of worker threads may run after the static objects of
// the process are destroyed (L5).
struct Registry {
  std::mutex m;              // protects states, and the creation and release of the table of blib
  std::unordered_set<void*> states;
  bool table_built = false;  // true while the table of blib exists
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a generation counter: a_finalize() releases the states and the table; the slots of the threads
// that still run would point at released memory, and the counter tells them to create new states, which
// makes the library usable again (L3).
std::atomic<long> generation{0};

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2). The slot is
// a trivial type with constant initialization, so no initialization code runs on access (L9).
struct Slot {
  void* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

// Releases the state of the calling thread, if it has one. Idempotent.
void release_own_state() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // why the generation check: a state of an earlier generation has been released by a_finalize(), and
  // its address may belong to a newer state of another thread by now.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    b_temp_free(slot.state);
  slot.state = nullptr;
}

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() { release_own_state(); }
};

// Builds the table of blib if it does not exist yet. Called with the registry lock held. The table is
// released only by a_finalize(), which holds the same lock: at most one table exists at any time, and
// a state of the current generation exists only while the table does.
void ensure_table_locked(Registry& r) {
  if (!r.table_built) {
    b_table_init();
    r.table_built = true;
  }
}

// The state of the calling thread: created at the first use in the thread, by whichever thread comes
// first. Fast path: one atomic load and one thread-local read, no lock.
void* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after a_finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    ensure_table_locked(r);
    void* s = b_temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace

extern "C" {

// Idempotent: a thread that is already initialized is not initialized again. No OpenMP construct and
// no OpenMP runtime inside, so it works in threads of any origin (L6).
void a_init_thread() { own_state(); }

// Idempotent. Releases only the state of the calling thread; the table of blib stays alive for the
// other threads, so it may be called while other threads still compute (L6).
void a_finalize_thread() { release_own_state(); }

long a_compute(long x) { return b_compute_with(x, own_state()); }

// Releases the states of all threads and the table of blib. Optional: without the call nothing is
// lost, the states stay reachable from alib until the process ends.
// Precondition: no other thread is inside alib, now or until a_finalize() returns, and no thread is
// computing with blib directly. alib cannot check this: a thread inside alib may use a released
// state, and blib requires its table to exist during every computation, also of the program's own
// b_compute() calls (L3, P3).
// The library is usable again afterwards: the states and the table are created at the first use of
// each thread. The states of threads that are still running when the process exits are intentionally
// left.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* s : r.states) b_temp_free(s);
  r.states.clear();
  // why a generation counter: the slots of the other threads still point at the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // a_finalize() safe while another thread is inside the library (L3).
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (r.table_built) {
    b_table_free();
    r.table_built = false;
  }
}

}  // extern "C"
