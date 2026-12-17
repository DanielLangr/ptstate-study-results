// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Threads of any origin may call compute() with no per-thread calls: the scratch state of a thread is
// created at its first use and kept in a registry. The per-thread functions remain for existing programs
// and are idempotent. global_fini() releases everything and requires that no other thread is inside the
// library; the library can be used again afterwards.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Trivial atomics: valid during static destruction and in threads that end late.
inline std::atomic<Table*> table{nullptr};
inline std::atomic<long> generation{0};  // incremented by global_fini()

// Never deleted: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Constant-initialized slot without destructor. A state of an older generation was released by
// global_fini() and must not be touched.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the thread exits. Nothing depends on it.
struct Owner {
  ~Owner() { release_own(); }
  static void release_own() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.m);
      if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
        delete slot.state;
    }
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

// Builds the global table (if it does not exist). Call once, in main, before the other functions.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the scratch states of all threads. Optional: without it the memory stays
// reachable until the process ends, but the table and states are then not destroyed. Precondition: no other
// thread is inside the library until it returns. The library can be used again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

// Not required. Creates the scratch state of the calling thread if it has none; idempotent.
inline void thread_init() { detail::own_state(); }

// Not required. Releases the scratch state of the calling thread; a later compute() creates a new one.
inline void thread_fini() { detail::Owner::release_own(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::own_state();
  return detail::compute_with(s, detail::ensure_table(), x);
}

}  // namespace tabkit

#endif
