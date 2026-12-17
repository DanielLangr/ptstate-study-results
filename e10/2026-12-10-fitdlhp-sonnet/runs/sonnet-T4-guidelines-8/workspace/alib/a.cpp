// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib keeps one blib temporary array per calling thread (explicit-state interface of blib), created at first
// use and kept in a registry. The global table of blib is built once, at first use, under a lock. The
// threads may come from any source: a_init_thread() and a_finalize_thread() are optional and idempotent,
// and contain no OpenMP construct. a_finalize() releases the table and all arrays; it requires that no
// other thread is inside alib, and alib stays usable afterwards. Nothing depends on a thread-exit hook.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

// Trivial atomics: valid during static destruction and in threads that end late.
std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> have_table{false};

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
thread_local Slot slot = {nullptr, 0};  // constant initialization

// Releases the array of an ending thread early; nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // an array of an earlier generation was released by a_finalize()
    if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;
  }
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

void a_finalize_thread() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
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
  if (have_table.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}
