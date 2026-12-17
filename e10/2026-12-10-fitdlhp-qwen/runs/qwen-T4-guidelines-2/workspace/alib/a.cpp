// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib is an adapter over blib (guideline P2): it owns the temporary arrays of blib through the
// explicit-state interface (b_temp_alloc / b_temp_free / b_compute_with) and it manages the global
// table of blib. It never uses the convenience interface (b_thread_init / b_thread_free / b_compute)
// of blib, so a program that also uses blib directly, with its own temporary arrays, does not
// interfere with alib.
//
// The management keeps every element of skills/ptstate-adapter/adapter.cpp; the "why" comments give
// the reason for each of them.

#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace {

// ---- contents of the lower library (blib) -------------------------------------------------------------
void* new_state() { return b_temp_alloc(); }
void delete_state(void* s) { b_temp_free(s); }
void global_init() { b_table_init(); }
void global_fini() { b_table_free(); }

// why a generation counter: the slots of the other threads still point at released states after
// a_finalize(); the counter tells them to create new states, which makes the library usable again
// after finalization. It does NOT make a_finalize() safe while another thread is inside the library
// (L3, P3).
std::atomic<long> generation{0};
// why an atomic flag: the table of blib is created once, by whichever thread comes first, under the
// lock of the registry (L2, L6). b_table_init() does not check whether a table exists already, so it
// must not be called more than once per table, and it is never called in a per-thread function for
// its own sake and never in an OpenMP construct, because the callers may be threads of any origin
// that do not form a team (L6).
std::atomic<bool> global_ready{false};

// why a registry: every state stays reachable from the library, so a_finalize() can release the
// states of all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the
// static objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<void*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  void* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};  // trivial type, constant initialization: no init code on access (L9)

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by a_finalize(),
    // and its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete_state(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The temporary array of the calling thread, created at the first use in the thread. Fast path: one
// atomic load and one thread-local read, no lock.
void* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after a_finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!global_ready.load(std::memory_order_relaxed)) {  // once, by whichever thread comes first
      global_init();
      global_ready.store(true, std::memory_order_release);
    }
    void* s = new_state();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

// Releases the state of the calling thread; a second call is a no-op (L6). Called by
// a_finalize_thread() and, at thread exit, by Owner.
void release_own_state() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    delete_state(slot.state);
  slot.state = nullptr;  // a later use in this thread creates a new state
}

}  // namespace

extern "C" {

// The table of blib is built on the first call, here or in a_compute(), once, under the lock of the
// registry (L2). The function is idempotent: a second call in an initialized thread, e.g., the
// primary thread of a team that has been initialized in the sequential part, does not replace the
// array (L6).
void a_init_thread() { (void)own_state(); }

// Releases only the array of the calling thread (L6): never the table, which is shared and is
// released by a_finalize(), and never the arrays of the other threads, which may still compute.
void a_finalize_thread() { release_own_state(); }

long a_compute(long x) { return b_compute_with(x, own_state()); }

// Optional process-level finalization (L3): releases the arrays of ALL threads and the table of
// blib. Precondition: no other thread is inside alib, now or until this call returns; the library
// cannot check that. Called at the end of main, after all threads that use alib have been joined or
// are idle workers of a runtime. Without the call nothing is lost: the arrays are only memory, and
// they stay reachable from the library until the process ends. The library can be used again after
// the call; the arrays of threads that are still running when the process ends are left on purpose.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* s : r.states) delete_state(s);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (global_ready.exchange(false, std::memory_order_acq_rel)) global_fini();
}

}  // extern "C"
