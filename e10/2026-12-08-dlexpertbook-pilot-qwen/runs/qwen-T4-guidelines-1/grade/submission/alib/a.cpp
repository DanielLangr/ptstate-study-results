// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib is an adapter over the explicit-state interface of blib (P2): it owns one temporary array per
// thread, created with b_temp_alloc() and released with b_temp_free(), and computes with
// b_compute_with(). It never calls the per-thread functions of blib (b_thread_init(),
// b_thread_free()), so a program that also uses blib directly in its threads holds arrays distinct from
// the ones of alib, and the two do not disturb each other.
//
// The global table of blib is built exactly once, by whichever a_init_thread() comes first, under the
// lock of the registry, and released only by a_finalize(). b_table_init() does not check whether a
// table exists already, and every a_init_thread() returns only when the table exists, so no table is
// ever built over a live one, and a thread that also uses blib directly may rely on the table from its
// a_init_thread() on, whatever the thread is (OpenMP, std::thread, or a pool).
//
// The array of a thread is released by its a_finalize_thread() and by a_finalize(), which releases the
// arrays of every thread, including those of idle workers of a runtime that never end (L2, L4). Nothing
// that must happen depends on a thread-exit hook; the hook of Owner only saves memory early.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

// why a generation counter: after a_finalize(), the slot of a thread that is still alive points to a
// released array; the counter tells that slot to create a new one instead of using the released
// address. An atomic of a trivial type has no destructor, so it is valid for the whole life of the
// process (L5).
std::atomic<long> generation{0};
// The table of blib exists: created at first use, released only by a_finalize().
std::atomic<bool> table_ready{false};

// why a registry: every array stays reachable from alib, so a_finalize() can release the arrays of
// threads that never call a_finalize_thread(), including the idle workers of a runtime (L2, L4).
// why "new" and never deleted: the thread-exit hooks of a worker may run after the static objects of
// the process are destroyed (L5).
struct Registry {
  std::mutex m;  // protects temps, and the creation and release of the table
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when alib is used from a static destructor after main (L2). Trivial type with
// constant initialization: no initialization code on access (L9).
struct Slot {
  void* temp;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

// why: releases the array when the OS thread exits. This only saves memory early; nothing depends on
// it, because the threads of a runtime may end during process exit or never, and a_finalize() releases
// every array anyway (L4).
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: an array of an earlier generation has been released by a_finalize(),
    // and its address may belong to a newer array of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;
  }
};

}  // namespace

extern "C" {

// Idempotent: a thread that is already initialized (e.g., the primary thread of a team after a use in
// the sequential part) is not initialized again (L6, P1). No OpenMP construct: the callers may be
// threads that do not form one team (L6).
void a_init_thread() {
  if (slot.temp != nullptr && slot.gen == generation.load(std::memory_order_acquire)) return;
  thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
  (void)owner;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (!table_ready.load(std::memory_order_relaxed)) {  // exactly once, by whichever thread comes first
    b_table_init();
    table_ready.store(true, std::memory_order_release);
  }
  void* t = b_temp_alloc();
  r.temps.insert(t);
  slot = {t, generation.load(std::memory_order_acquire)};
}

// Idempotent: the array of a thread that has none (never initialized, or already finalized) is not
// released twice (L6).
void a_finalize_thread() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// The thread must have called a_init_thread() (and not a_finalize_thread() since then); otherwise the
// computation is a bad use and returns -1, as a use of blib without its array does.
long a_compute(long x) {
  void* t = (slot.temp != nullptr && slot.gen == generation.load(std::memory_order_acquire)) ? slot.temp
                                                                                             : nullptr;
  return b_compute_with(x, t);
}

// Allowed only while no other thread is inside alib (L3, P3): releases the arrays of every thread,
// including the ones of the idle workers of a runtime, and the table, so that nothing is left behind
// when the program ends. alib can be used again afterwards.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.temps) b_temp_free(t);
  r.temps.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}  // extern "C"
