// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib, so it works with threads of any origin. Each thread
// owns a temporary array that is created at first use (a_init_thread() or a_compute()), kept in a registry,
// and released by a_finalize_thread(), at thread exit, or by a_finalize(). The table of blib is built
// once, at first use, and released by a_finalize(); it is never released while threads may compute.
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

// Releases the state of the calling thread, if it belongs to the current generation.
void release_own() {
  if (slot.state == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    b_temp_free(slot.state);
  slot.state = nullptr;
}

// Only a release at thread exit; nothing depends on it (a_finalize() releases the rest).
struct Owner {
  ~Owner() { release_own(); }
};

void* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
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

void a_finalize_thread() { release_own(); }

long a_compute(long x) { return b_compute_with(x, own_state()); }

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
