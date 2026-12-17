// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib (b_temp_alloc, b_compute_with), so it works with threads
// of any origin. The state of a thread is created at first use and kept in a registry; it is released by
// a_finalize_thread() of its thread, at thread exit, or by a_finalize() for all threads. The table of blib
// is built at first use under a lock and released by a_finalize(). a_init_thread() and a_finalize_thread()
// contain no OpenMP construct and are idempotent; programs that call blib directly keep working, because
// a_init_thread() makes sure that the table exists and alib never calls b_thread_init()/b_thread_free().
//
// a_finalize() is optional; it may be called only while no other thread is inside alib or uses blib. The
// library is usable afterwards. States of threads still running at process exit are left on purpose.
#include "a.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};      // incremented by a_finalize()
std::atomic<bool> have_table{false};  // true while the table of blib built by alib exists

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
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
thread_local Slot slot = {nullptr, 0};  // constant initialization

// Releases the state early when the thread exits; nothing depends on it (L4).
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

void a_finalize_thread() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.temp) != 0)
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
  for (void* t : r.states) b_temp_free(t);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (have_table.load(std::memory_order_relaxed)) {
    b_table_free();
    have_table.store(false, std::memory_order_release);
  }
}

}
