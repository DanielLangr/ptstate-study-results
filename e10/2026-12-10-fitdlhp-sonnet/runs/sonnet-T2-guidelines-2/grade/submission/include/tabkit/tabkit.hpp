// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created at the first compute() in that thread, is owned by the library,
// and is released at thread exit or by global_fini(). thread_init() and thread_fini() are kept for existing
// programs; they are not needed. global_init() is also optional: the table is created at first use.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<long> generation{0};  // incremented by global_fini()
inline std::atomic<Table*> table{nullptr};

// Trivial type, constant initialization: usable at any time in the thread.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the thread exits; nothing depends on it (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by global_fini().
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;
  }
};

inline Table* ensure_table() {
  Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table.store(t, std::memory_order_release);
    }
  }
  return t;
}

// The state of the calling thread; created at first use. One atomic load and one thread-local read.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    State* s = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// Builds the global table. Optional; idempotent.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of all threads. Optional for memory, but call it at the end of
// main. Precondition: no other thread is inside the library. The library can be used again afterwards.
// States of threads still running at process exit are left on purpose.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Not needed any more; idempotent. Creates the state of the calling thread if it does not exist.
inline void thread_init() { (void)detail::own_state(); }

// Not needed any more; does nothing. The state is kept for reuse and released at thread exit or by
// global_fini().
inline void thread_fini() {}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::ensure_table(), x); }

}  // namespace tabkit

#endif
