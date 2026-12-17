// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns the state of blib that it hides: one temporary array per OS thread, created at first use,
// and released by a_finalize_thread(), by a_finalize(), and when the OS thread ends. The global table
// of blib is created at first use by whichever thread comes first, and released only by a_finalize().
// alib uses the explicit-state interface of blib (b_temp_alloc, b_temp_free, b_compute_with), so a
// program that also uses the convenience interface of blib (b_thread_init, b_compute, b_thread_free)
// next to alib manages different arrays; the two do not interfere (L1).
#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace {

// The generation of the states; incremented by a_finalize(). A slot of an earlier generation holds a
// pointer to an array that a_finalize() has released; the thread creates a new one and never releases
// the old one twice.
std::atomic<long> generation{0};

// The global table of blib is alive. Created at first use, under the lock of the registry (L2), not in
// an exported per-thread function and not in an OpenMP construct (L6); released only by a_finalize().
std::atomic<bool> table_ready{false};

// why a registry: every array stays reachable from alib, so a_finalize() can release the arrays of all
// threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: the thread-exit hooks of workers of a runtime may run after the static
// objects of the program have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects the arrays and the creation and release of the table
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when alib is used from a static destructor after main (L2, L4).
struct Slot {
  void* temp;  // the temporary array of blib of the calling thread, or nullptr
  long gen;
};
thread_local Slot slot = {nullptr, 0};  // constant initialization: no code runs on first access (L9)

// why: releases the array when the OS thread ends. This only saves memory early; nothing that must
// happen depends on it, because workers of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: an array of an earlier generation has been released by a_finalize(),
    // and its address may belong to a new array of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;  // a later use in this thread creates a new array
  }
};

// The global table of blib, created at first use by whichever thread comes first (L2).
void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_ready.load(std::memory_order_relaxed)) {
    b_table_init();  // blib: called by one thread; at most one table may exist at any time
    table_ready.store(true, std::memory_order_release);
  }
}

// The temporary array of the calling thread, created at first use or after a_finalize() (L2). It does
// not touch the table; a_compute() calls ensure_table() first.
void* own_temp() {
  if (slot.temp == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    void* t = b_temp_alloc();  // blib: callable in any thread (explicit-state interface)
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.temps.insert(t);
    slot = {t, generation.load(std::memory_order_acquire)};
  }
  return slot.temp;
}

// Releases the array of the calling thread, if it has one. Idempotent (L6). It does not touch the
// table. The thread may use alib again afterwards; a new array is created at the first use.
void release_own_temp() {
  if (slot.temp == nullptr) return;
  void* t = slot.temp;
  long g = slot.gen;
  slot.temp = nullptr;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // The generation check: an array of an earlier generation has been released by a_finalize().
  if (g == generation.load(std::memory_order_acquire) && r.temps.erase(t) != 0) b_temp_free(t);
}

}  // namespace

extern "C" {

// Creates the state of the calling thread if it has none. Idempotent: a thread that is already
// initialized is not initialized again (L6), and the global table of blib is not built here (L6).
void a_init_thread() { own_temp(); }

// Releases the array of the calling thread. Idempotent (L6). It does not release the global table of
// blib; that is done only by a_finalize() (L6).
void a_finalize_thread() { release_own_temp(); }

long a_compute(long x) {
  ensure_table();
  return b_compute_with(x, own_temp());
}

// Releases the arrays of all threads and the global table of blib.
// Precondition: no other thread is inside alib, now or until a_finalize() returns (L3). alib cannot
// check this; a_finalize_thread() of a thread that ends before the call makes it hold for that thread.
// The call is optional: without it, the arrays and the table are released when the threads end and
// when the process ends. alib can be used again after the call: the table and the arrays are recreated
// at the first use. The arrays of threads that are still running when the process exits are left
// on purpose; releasing them is only safe while the library can be reached from them (L10).
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.temps) b_temp_free(t);
  r.temps.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}  // extern "C"
