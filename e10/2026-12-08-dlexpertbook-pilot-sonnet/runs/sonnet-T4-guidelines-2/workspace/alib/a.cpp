// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses only the explicit-state interface of blib, so it neither depends on nor disturbs blib's own
// per-thread state. Each thread that calls a_compute() gets a temporary array at first use, owned by a
// registry. The table of blib is built at first use under a lock. a_finalize() releases the arrays of all
// threads and the table; alib can be used again afterwards. a_init_thread() and a_finalize_thread() are
// idempotent no-ops kept for existing programs (they contain no OpenMP construct).
// a_finalize() requires that no other thread is inside alib.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};      // incremented by a_finalize()
std::atomic<bool> table_ready{false};  // true while the table built by alib exists

// Never destroyed: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects temps and the creation and release of the table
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

// Releases the array early when the thread exits; nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;
  }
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

void a_init_thread() {}

void a_finalize_thread() {}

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
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}
