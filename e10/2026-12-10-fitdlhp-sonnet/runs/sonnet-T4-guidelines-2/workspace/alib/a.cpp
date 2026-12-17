// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib uses the explicit-state interface of blib. The temporary array of a thread is hidden state owned by
// alib: created at the first use in a thread, kept in a registry, released by a_finalize_thread() (early),
// at thread exit (memory only), or by a_finalize() (all). The table of blib is built once, at first use,
// under a lock, and released by a_finalize(). The per-thread functions are idempotent and contain no OpenMP
// construct, so they work with threads of any origin. Programs that call b_thread_init() and friends
// themselves are not affected: alib never touches the thread-local array of blib.
//
// a_finalize(): optional (only memory is held); no other thread may be inside alib while it runs.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

std::atomic<long> generation{0};  // incremented by a_finalize()
std::atomic<bool> table_ready{false};

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects temps and the table's creation and release
  std::unordered_set<void*> temps;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial type, constant initialization: usable at any time.
struct Slot {
  void* temp;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

void release_own() {
  if (slot.temp == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // A temp of an earlier generation was released by a_finalize(); its address may be reused.
  if (slot.gen == generation.load(std::memory_order_acquire) && r.temps.erase(slot.temp) != 0)
    b_temp_free(slot.temp);
  slot.temp = nullptr;
}

// Releases memory early when the thread exits; nothing depends on it.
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
  if (table_ready.exchange(false, std::memory_order_acq_rel)) b_table_free();
}

}
