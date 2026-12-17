// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib is an adapter over the explicit-state interface of blib (b_temp_alloc, b_temp_free,
// b_compute_with): every thread that uses alib owns one temporary array of blib, alib keeps all of
// them in a registry, and the global table of blib is built at first use, under a lock, and released
// only by a_finalize(). The exported per-thread functions are idempotent and contain no OpenMP
// construct, so they work from threads of any origin: teams of OpenMP (any runtime) as well as
// std::thread or pool threads. blib's own per-thread interface (b_thread_init/b_thread_free and its
// per-thread array) is not used, so a program that also uses blib directly next to alib is not
// disturbed: it manages its own arrays, and the table that it relies on stays alive until a_finalize().
#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace {

// why: the generation tells the slots of the other threads that their arrays have been released by
// a_finalize(); they create new ones at the next use, which also rebuilds the table, so the library
// can be used again afterwards (L3).
std::atomic<long> generation{0};
// why: set while the table of blib exists; accessed only under the lock of the registry. b_table_init()
// does not check whether a table exists already, so it is called only under the lock and only while
// this is false: at most one table at any time, and none is built while another one exists.
std::atomic<bool> table_ready{false};

// why a registry: every array stays reachable from alib, so one thread can release the arrays of all
// threads, including those of pool threads that never end and those of threads that end without a call
// of a_finalize_thread() (L2, L4).
// why "new" and never deleted: the thread-exit hooks of workers may run after the static objects of
// the program have been destroyed, so nothing they reach may be destroyed (L5).
struct Registry {
  std::mutex m;  // protects the set, and the build and the release of the table of blib
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: a trivial variable with constant initialization (L9), usable also
// after the Owner of the thread is gone.
struct Slot {
  void* temp;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

// why: releases the array of the thread when the OS thread exits, so a thread that ends without a call
// of a_finalize_thread() leaves nothing behind. This only saves memory early; nothing depends on it,
// because the exit hooks of the workers of a runtime may run late, never, or after the clean-up of the
// program (L4).
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: an array of an earlier generation has been released by a_finalize(),
    // and its address may belong to a newer array of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;  // a later use in this thread creates a new array
  }
};

// The array of the calling thread; created at first use, owned and kept by alib. Fast path: one
// thread-local read, no lock.
void* own_temp() {
  if (slot.temp == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!table_ready.load(std::memory_order_relaxed)) {  // first use in the process
      b_table_init();
      table_ready.store(true, std::memory_order_release);
    }
    void* t = b_temp_alloc();
    r.temps.insert(t);
    slot = {t, generation.load(std::memory_order_acquire)};
  }
  return slot.temp;
}

// Releases the array of the calling thread if it has one that is still registered.
void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // why the generation check: as in Owner; an array released by a_finalize() is not released again.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;  // a later use in this thread creates a new array
}

}  // namespace

extern "C" {

// Idempotent: a thread that is already initialized (the primary thread of a team after a use in the
// sequential part) is not initialized again, so no array is lost (L6). No OpenMP construct: the
// callers may be threads that do not form one team.
void a_init_thread() { own_temp(); }

// Idempotent: releases the array of the calling thread. Releases nothing global: the table stays
// alive for the other threads and for a program that uses blib directly next to alib.
void a_finalize_thread() { release_own(); }

long a_compute(long x) { return b_compute_with(x, own_temp()); }

// Optional. Precondition: no other thread is inside alib, now or until this call returns; alib cannot
// check this, and a thread that still is uses released state (L3). Releases the arrays of ALL threads,
// including those that ended without a call of a_finalize_thread(), and the table of blib. alib can be
// used again afterwards: the generation makes the slots of the other threads self-renew, and the table
// is rebuilt at the next first use.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.temps) b_temp_free(t);
  r.temps.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}  // extern "C"
