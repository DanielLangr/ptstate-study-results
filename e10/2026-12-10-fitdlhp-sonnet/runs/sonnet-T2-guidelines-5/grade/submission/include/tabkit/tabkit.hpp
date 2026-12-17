// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created at the first compute() in that thread, is owned by the library,
// and is released at thread exit or by global_fini(). Programs need no per-thread calls; thread_init() and
// thread_fini() remain for existing programs.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Trivial atomics: valid during the whole life of the process, also during static destruction.
inline std::atomic<Table*> table{nullptr};
inline std::atomic<long> generation{0};  // incremented by global_fini()

// Never destroyed: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Slot of trivial type with constant initialization: no destructor, no initialization code on access.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the thread exits. Nothing depends on it.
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

inline bool slot_valid() {
  return slot.state != nullptr && slot.gen == generation.load(std::memory_order_acquire);
}

// The state of the calling thread; created at first use.
inline State* own_state() {
  if (!slot_valid()) {
    thread_local Owner owner;
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (detail::table.load(std::memory_order_relaxed) == nullptr)
    detail::table.store(new Table, std::memory_order_release);
}

// Releases the global table and the scratch states of all threads. Optional for memory, but call it once at
// the end of main (and before dlclose). Precondition: no other thread is inside the library. The library
// can be used again after global_init().
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);  // slots of other threads become stale
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional. Makes sure the calling thread has a scratch state; does nothing if it has one already.
inline void thread_init() { detail::own_state(); }

// Optional. Releases the scratch state of the calling thread; a later compute() creates a new one.
inline void thread_fini() {
  if (detail::slot.state == nullptr) return;
  if (detail::slot_valid()) {
    detail::Registry& r = detail::registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (r.states.erase(detail::slot.state) != 0) delete detail::slot.state;
  }
  detail::slot.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::table, x); }

}  // namespace tabkit

#endif
