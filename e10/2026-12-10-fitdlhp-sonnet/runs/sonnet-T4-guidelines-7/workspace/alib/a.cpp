// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns its state and does not depend on the threads that call it. The global table of blib is built
// at first use under a lock, once, and released by a_finalize(). The temporary array of a thread is built
// by b_temp_alloc() at the thread's first use, kept in a registry, and released by a_finalize_thread() of
// that thread, at thread exit, or by a_finalize(). blib's per-thread convenience functions are not used,
// so that a thread of a program that calls b_thread_init() itself is not disturbed.
//
// a_init_thread() and a_finalize_thread() are idempotent and contain no OpenMP construct. a_finalize() is
// optional (it releases the table and all temporary arrays); call it only when no other thread is inside
// alib. The library is usable afterwards. Arrays of threads still running at process exit stay allocated.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

// Trivially destructible: valid during static destruction and in late-ending threads.
std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> have_table{false};

// Never destroyed: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects temps and the table's creation and release
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  void* temp;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // An array of an earlier generation was released by a_finalize(); its address may be reused.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// Releases the array early at thread exit; nothing depends on it.
struct Owner {
  ~Owner() { release_own(); }
};

void ensure_table() {
  if (have_table.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!have_table.load(std::memory_order_relaxed)) {
    b_table_init();
    have_table.store(true, std::memory_order_release);
  }
}

void* own_temp() {
  if (slot.temp == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    void* t = b_temp_alloc();
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.temps.insert(t);
    slot = {t, generation.load(std::memory_order_acquire)};
  }
  return slot.temp;
}

}  // namespace

extern "C" {

void a_init_thread() {
  ensure_table();
  own_temp();
}

void a_finalize_thread() { release_own(); }

long a_compute(long x) {
  ensure_table();
  return b_compute_with(x, own_temp());
}

void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.temps) b_temp_free(t);
  r.temps.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (have_table.load(std::memory_order_relaxed)) {
    b_table_free();
    have_table.store(false, std::memory_order_release);
  }
}

}
