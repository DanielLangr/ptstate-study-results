// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The per-thread calls are optional: compute() creates the scratch state of the calling thread on first
// use, and the state is released when the thread ends or at global_fini(), whichever comes first.
// thread_init() and thread_fini() remain valid and cheap: thread_init() does nothing if the thread has a
// state already, and thread_fini() releases the state early (a later compute() creates a new one).
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Incremented by global_fini(), which releases all states; states of an older generation are gone.
inline std::atomic<unsigned long> generation{0};

// All live states. Intentionally leaked, so that threads that end after static destruction stay safe.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The state of the calling thread; trivially destructible, so it is usable at any time.
struct Slot {
  State* state;
  unsigned long gen;
};
inline thread_local Slot slot{nullptr, 0};

// Releases the state of the calling thread if it is still owned by the thread.
inline void release_slot() {
  Slot s = slot;
  slot = Slot{nullptr, 0};
  if (s.state == nullptr) return;
  Registry& r = registry();
  bool owned;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    owned = s.gen == generation.load() && r.states.erase(s.state) == 1;
  }
  if (owned) delete s.state;
}

// Releases the state of a thread when the thread ends.
struct ThreadGuard {
  ~ThreadGuard() { release_slot(); }
};

inline State* acquire_state() {
  if (slot.state != nullptr && slot.gen == generation.load(std::memory_order_acquire)) return slot.state;
  if (table.load() == nullptr) return nullptr;
  static thread_local ThreadGuard guard;  // registers the release at thread end
  (void)guard;
  Registry& r = registry();
  State* s = new State;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    r.states.insert(s);
    slot = Slot{s, generation.load()};
  }
  return s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  Table* expected = nullptr;
  Table* t = new Table;
  if (!detail::table.compare_exchange_strong(expected, t)) delete t;
}

// Releases the global table and all scratch states. Call once, at the end of main.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    detail::generation.fetch_add(1);
    for (State* s : r.states) delete s;
    r.states.clear();
  }
  detail::slot = detail::Slot{nullptr, 0};
  delete detail::table.exchange(nullptr);
}

// Builds the scratch state of the calling thread unless it has one. Optional.
inline void thread_init() { (void)detail::acquire_state(); }

// Releases the scratch state of the calling thread. Optional.
inline void thread_fini() { detail::release_slot(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) { return detail::compute_with(detail::acquire_state(), detail::table, x); }

}  // namespace tabkit

#endif
