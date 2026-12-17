// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib: every thread that uses alib owns one temporary array
// (created by a_init_thread() or at the first a_compute(), released by a_finalize_thread()). The table of
// blib is built once, by whichever thread comes first, and released by a_finalize(). No OpenMP construct
// is used, so threads of any origin can call all four functions.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};
bool table_ready = false;  // guarded by the registry mutex

struct Registry {  // never destroyed
  std::mutex m;
  std::unordered_set<void*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  void* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

void* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!table_ready) {
      b_table_init();
      table_ready = true;
    }
    void* s = b_temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace

extern "C" {

void a_init_thread() { own_state(); }

void a_finalize_thread() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    b_temp_free(slot.state);
  slot.state = nullptr;
}

long a_compute(long x) { return b_compute_with(x, own_state()); }

// Precondition: no other thread is inside alib.
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (void* s : r.states) b_temp_free(s);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready) {
    b_table_free();
    table_ready = false;
  }
}

}
