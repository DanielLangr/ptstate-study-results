// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib keeps one temporary array of blib per thread, in its own registry, and uses blib's explicit-state
// interface only (never blib's thread-local array, which belongs to the program's own blib calls). The
// table of blib is built at first use under a lock and released by a_finalize(). The per-thread functions
// work for threads of any origin: a_init_thread() only makes sure the state exists (idempotent),
// a_finalize_thread() does nothing, and a_finalize() releases all states and the table. a_finalize() must
// be called while no other thread is inside alib; alib is usable again afterwards.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> table_built{false};

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects states and the table's creation and release
  std::unordered_set<void*> states;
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

// Releases the array early when the thread ends; nothing depends on it (L4).
struct Owner {
  ~Owner() {
    if (slot.temp == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.temp) != 0)
      b_temp_free(slot.temp);
    slot.temp = nullptr;
  }
};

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
    thread_local Owner owner;
    (void)owner;
    void* t = b_temp_alloc();
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(t);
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

void a_finalize_thread() {}

long a_compute(long x) {
  ensure_table();
  return b_compute_with(x, own_temp());
}

void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* t : r.states) b_temp_free(t);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_built.load(std::memory_order_relaxed)) {
    b_table_free();
    table_built.store(false, std::memory_order_release);
  }
}

}
