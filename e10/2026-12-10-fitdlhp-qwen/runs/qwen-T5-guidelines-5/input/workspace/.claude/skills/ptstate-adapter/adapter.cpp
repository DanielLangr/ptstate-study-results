// Adapter over a third-party library with an explicit-state interface (guideline P2). Copy and adapt the
// four places marked ADAPT. The management is the one of skills/ptstate-library/mylib.cpp; see the "why"
// comments there. Keep this code in ONE source file of the lowest layer that uses the library.
#include "adapter.hpp"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib.h"  // ADAPT: the third-party library

namespace xlib_adapter {
namespace {

// ADAPT: the state type of the library and how it is created and released.
using State = xlib_temp;
State* new_state() { return xlib_temp_alloc(); }
void delete_state(State* s) { xlib_temp_free(s); }

// ADAPT: global initialization and finalization of the library, if it has any (otherwise empty).
void global_init() { xlib_table_init(); }
void global_fini() { xlib_table_free(); }

std::atomic<long> generation{0};
std::atomic<bool> global_ready{false};

struct Registry {  // never destroyed
  std::mutex m;
  std::unordered_set<State*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  State* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete_state(slot.state);
    slot.state = nullptr;
  }
};

State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!global_ready.load(std::memory_order_relaxed)) {  // once, by whichever thread comes first
      global_init();
      global_ready.store(true, std::memory_order_release);
    }
    State* s = new_state();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace

// ADAPT: one wrapper for each function of the library that the program uses.
double compute(double x) { return xlib_compute(own_state(), x); }

void finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete_state(s);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (global_ready.exchange(false, std::memory_order_acq_rel)) global_fini();
}

}  // namespace xlib_adapter
