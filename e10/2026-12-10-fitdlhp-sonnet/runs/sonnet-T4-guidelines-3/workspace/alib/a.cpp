// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib (b_temp_alloc, b_compute_with) and owns one temporary
// array per calling thread, created at first use, whatever the origin of the thread (OpenMP, std::thread,
// pool). The table of blib is built once at first use, under a lock, and released by a_finalize().
//
// a_init_thread() and a_finalize_thread() are idempotent and contain no OpenMP construct. They may be
// called in any thread, any number of times. a_finalize() is optional (it only releases memory); call it
// when no other thread is inside alib. The library is usable afterwards.
//
// alib does not call b_thread_init()/b_thread_free(): programs that use blib directly call them in their
// own threads. The table stays alive until a_finalize(), so such programs find it as before.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> have_table{false};

// Never destroyed: threads may end after static destruction (L5).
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

void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// Only saves memory early at thread exit; nothing depends on it (L4).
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
  if (have_table.exchange(false)) b_table_free();
}

}
