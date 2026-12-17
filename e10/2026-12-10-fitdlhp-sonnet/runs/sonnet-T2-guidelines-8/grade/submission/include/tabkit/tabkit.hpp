// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created at the first compute() in the thread, is owned by the library,
// and is released at thread exit or by global_fini(). Per-thread calls are not needed; thread_init() and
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

// Atomics of trivial type have no destructor: valid during static destruction and in late-ending threads.
inline std::atomic<long> generation{0};           // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by global_fini()

// Never deleted: worker threads may end after static objects have been destroyed.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial type, constant initialization: no initialization code on access, usable late in thread life.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the OS thread exits. Nothing depends on it.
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

inline const Table* ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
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

// The state of the calling thread; created at first use.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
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

// Optional. Builds the global table if it does not exist yet; idempotent.
inline void global_init() { detail::ensure_table(); }

// Optional; releases the scratch states of ALL threads and the global table. Precondition: no other thread
// is inside the library until it returns (e.g., call at the end of main after threads are joined or idle).
// Without it, nothing is lost: memory stays reachable until the process ends. The library is usable again
// afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Optional and idempotent: creates the scratch state of the calling thread if it does not exist.
inline void thread_init() { detail::own_state(); }

// Optional and idempotent: releases the scratch state of the calling thread early; a later use creates a new one.
inline void thread_fini() {
  detail::Slot& s = detail::slot;
  if (s.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (s.gen == detail::generation.load(std::memory_order_acquire) && r.states.erase(s.state) != 0) delete s.state;
  s.state = nullptr;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::own_state(), detail::ensure_table(), x); }

}  // namespace tabkit

#endif
