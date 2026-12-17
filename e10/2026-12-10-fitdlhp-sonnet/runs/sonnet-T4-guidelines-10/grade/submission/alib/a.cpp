// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib: the temporary array of a thread is created at first use,
// kept in a registry, and released by a_finalize_thread() of that thread, at thread exit, or by
// a_finalize(). The global table of blib is created at first use under a lock and released by
// a_finalize(). All four functions may be called from any thread, any number of times; none of them
// contains an OpenMP construct, and none depends on blib's per-thread functions.
//
// a_finalize() is optional (it only releases memory); call it only while no other thread is inside alib.
// alib is usable afterwards.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};      // incremented by a_finalize()
std::atomic<bool> table_exists{false};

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
thread_local Slot slot = {nullptr, 0};  // trivial, constant-initialized

void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // A state of an earlier generation was released by a_finalize().
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// Only saves memory early; nothing depends on it (L4).
struct Owner {
  ~Owner() { release_own(); }
};

void ensure_table() {
  if (table_exists.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_exists.load(std::memory_order_relaxed)) {
    b_table_init();
    table_exists.store(true, std::memory_order_release);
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
  if (table_exists.load(std::memory_order_relaxed)) {
    b_table_free();
    table_exists.store(false, std::memory_order_release);
  }
}

}
