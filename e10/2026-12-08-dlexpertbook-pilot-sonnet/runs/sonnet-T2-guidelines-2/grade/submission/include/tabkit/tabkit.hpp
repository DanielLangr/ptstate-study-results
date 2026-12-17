// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Threads of any origin may call compute() without per-thread calls: the library creates the scratch state
// of a thread at its first use, keeps it in a registry, and releases it when the thread exits or in
// global_fini(). The table is created at first use (or in global_init()), under a lock.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Trivial atomics: valid during the whole life of the process, also during static destruction (L5).
inline std::atomic<long> generation{0};  // incremented by global_fini()
inline std::atomic<const Table*> table{nullptr};

// Never destroyed: threads may end after static destruction (L5). Protects states and table creation/release.
struct Registry {
  std::mutex m;
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Slot of trivial type with constant initialization (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the thread exits. Nothing depends on it (L4): global_fini() releases the
// states of threads that never end.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by global_fini(); its address may be reused.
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

inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed once per thread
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

// Builds the global table (if it does not exist). Optional: compute() builds it at first use.
inline void global_init() { detail::ensure_table(); }

// Releases the states of all threads and the table. Optional; precondition: no other thread is inside the
// library, now or until it returns (threads joined or idle workers). The library is usable afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Kept for existing programs. Idempotent: makes sure the calling thread has a state.
inline void thread_init() { detail::own_state(); }

// Kept for existing programs. A no-op: the state stays with the thread for reuse and is released at thread
// exit or in global_fini().
inline void thread_fini() {}

// 2 * x + 1, computed with the state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::own_state();
  return detail::compute_with(s, detail::ensure_table(), x);
}

}  // namespace tabkit

#endif
