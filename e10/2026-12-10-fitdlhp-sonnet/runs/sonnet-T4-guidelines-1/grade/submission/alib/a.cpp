// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns its state (guidelines L2): the table of blib is built at first use under a lock and released
// by a_finalize(); the temporary array of each thread is built at first use through the explicit-state
// interface of blib, kept in a registry, and released at thread exit, by a_finalize_thread(), or by
// a_finalize(). The per-thread functions are idempotent and contain no OpenMP construct. The thread-local
// convenience array of blib is never used, so that programs that use it directly are not disturbed.
#include "a.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> table_ready{false};

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects temps, and the creation and release of the table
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
thread_local Slot slot = {nullptr, 0};  // constant initialization, no destructor

void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // A temp of an earlier generation was released by a_finalize(); its address may be reused.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// Releases the temp when the thread exits; saves memory early, nothing depends on it (L4).
struct Owner {
  ~Owner() { release_own(); }
};

void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_ready.load(std::memory_order_relaxed)) {
    b_table_init();
    table_ready.store(true, std::memory_order_release);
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
  // The table also serves programs that call blib directly next to alib.
  ensure_table();
  own_temp();
}

void a_finalize_thread() { release_own(); }

long a_compute(long x) {
  ensure_table();
  return b_compute_with(x, own_temp());
}

// Precondition: no other thread is inside alib. Optional; alib is usable afterwards.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.temps) b_temp_free(t);
  r.temps.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}
