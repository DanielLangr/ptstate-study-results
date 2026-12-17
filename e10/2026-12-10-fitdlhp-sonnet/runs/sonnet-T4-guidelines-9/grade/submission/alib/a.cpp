// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns its per-thread state: one blib temporary array per calling thread, obtained through blib's
// explicit-state interface (b_temp_alloc, b_compute_with), so alib never touches the thread-local array
// of blib's convenience interface that programs may use directly. The states are created at first use,
// kept in a registry, released by a_finalize_thread() (early) and by a_finalize() (all). The table of blib
// is built at first use under a lock and released by a_finalize().
//
// a_init_thread() and a_finalize_thread() are idempotent, contain no OpenMP construct, and work in
// threads of any origin. a_finalize() requires that no other thread is inside alib; alib is usable again
// afterwards.
#include "a.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> table_built{false};

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects temps, and the building and release of the table
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial type, constant initialization: usable at any time in any thread.
struct Slot {
  void* temp;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

void ensure_table() {
  if (table_built.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_built.load(std::memory_order_relaxed)) {
    b_table_init();
    table_built.store(true, std::memory_order_release);
  }
}

void* own_temp() {
  if (slot.temp == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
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
  // Programs that call blib directly rely on the table existing after this call.
  ensure_table();
  own_temp();
}

void a_finalize_thread() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  {
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by a_finalize() already.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
  }
  slot = {nullptr, 0};
}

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
  if (table_built.load(std::memory_order_relaxed)) {
    b_table_free();
    table_built.store(false, std::memory_order_release);
  }
}

}
