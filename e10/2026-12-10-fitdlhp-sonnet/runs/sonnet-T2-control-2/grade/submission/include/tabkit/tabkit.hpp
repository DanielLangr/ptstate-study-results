// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// The scratch state of one thread. It is created on first use (or by thread_init()) and released by
// thread_fini(), by global_fini(), or when the thread exits, whichever comes first.
struct Slot {
  std::atomic<State*> state{nullptr};
};

// All live slots, so that global_fini() can release the states of threads that are still running.
// Never destroyed, so that threads that end during process exit can still use it.
struct Registry {
  std::mutex mutex;
  std::vector<Slot*> slots;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Owned by its thread; releases the thread's state and slot when the thread ends.
struct Holder {
  Slot* slot = nullptr;
  ~Holder() {
    if (slot == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.slots.erase(std::remove(r.slots.begin(), r.slots.end(), slot), r.slots.end());
    delete slot->state.exchange(nullptr);
    delete slot;
    slot = nullptr;
  }
};

inline thread_local Holder holder;

inline Slot& my_slot() {
  if (holder.slot == nullptr) {
    Registry& r = registry();
    Slot* s = new Slot;
    std::lock_guard<std::mutex> lock(r.mutex);
    r.slots.push_back(s);
    holder.slot = s;
  }
  return *holder.slot;
}

// The state of the calling thread; created if it does not exist.
inline State* my_state() {
  Slot& s = my_slot();
  State* st = s.state.load(std::memory_order_relaxed);
  if (st == nullptr) {
    st = new State;
    s.state.store(st, std::memory_order_relaxed);
  }
  return st;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and the scratch states of all threads. Call once, at the end of main, when no
// other thread uses the library any more.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (detail::Slot* s : r.slots) delete s->state.exchange(nullptr);
}

// Builds the scratch state of the calling thread, if it does not exist yet. Optional: compute() does it
// on demand.
inline void thread_init() { detail::my_state(); }

// Releases the scratch state of the calling thread. Optional; a state that is still there is released when
// the thread ends or in global_fini(). compute() builds a new one if the thread continues to use it.
inline void thread_fini() {
  if (detail::holder.slot == nullptr) return;
  delete detail::holder.slot->state.exchange(nullptr);
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  const Table* t = detail::table.load();
  return detail::compute_with(t ? detail::my_state() : nullptr, t, x);
}

}  // namespace tabkit

#endif
