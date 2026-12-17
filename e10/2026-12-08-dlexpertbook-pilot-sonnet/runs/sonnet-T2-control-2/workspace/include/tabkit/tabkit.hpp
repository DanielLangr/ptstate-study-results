// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Design: every thread gets its scratch state lazily on its first compute(). The state is owned by a slot
// that is registered in a process-wide registry. A thread destroys its own state when it ends (destructor
// of a thread_local holder); global_fini() destroys the states of all threads that are still alive but
// idle, since a runtime may end its workers without running thread-local destructors. The table is built
// on first use. thread_init() and thread_fini() are therefore cheap: thread_init() only makes sure that
// the state exists, and thread_fini() keeps the state for reuse (it is released at thread end or by
// global_fini()).
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The state of one thread. Owned by the thread's holder; s is guarded by Registry::mu when it is changed.
struct Slot {
  State* s = nullptr;
};

// Process-wide data. Allocated once and never freed, so that it outlives every thread-local destructor.
struct Registry {
  std::mutex mu;
  std::unordered_set<Slot*> slots;
  std::atomic<Table*> table{nullptr};
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Destroys all states and the table. Only valid when no other thread uses the library.
inline void release_all() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mu);
  for (Slot* sl : r.slots) {
    delete sl->s;
    sl->s = nullptr;
  }
  delete r.table.exchange(nullptr);
}

// Cleans up at the end of the program or when the shared library is unloaded.
struct Cleanup {
  ~Cleanup() { release_all(); }
};
inline Cleanup cleanup;

inline thread_local Slot* tls_slot = nullptr;
inline thread_local bool tls_dead = false;  // the holder of this thread has been destroyed

struct Holder {
  Slot* slot;
  explicit Holder(Slot* s) : slot(s) {}
  ~Holder() {
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mu);
      r.slots.erase(slot);
      delete slot->s;
      slot->s = nullptr;
    }
    delete slot;
    tls_slot = nullptr;
    tls_dead = true;
  }
};

inline Slot* make_slot() {
  Slot* sl = new Slot;
  {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mu);
    r.slots.insert(sl);
  }
  thread_local Holder holder(sl);  // registers the destructor of this thread
  (void)holder;
  tls_slot = sl;
  return sl;
}

inline const Table* get_table() {
  Registry& r = registry();
  Table* t = r.table.load(std::memory_order_acquire);
  if (t) return t;
  std::lock_guard<std::mutex> lock(r.mu);
  t = r.table.load(std::memory_order_relaxed);
  if (!t) {
    t = new Table;
    r.table.store(t, std::memory_order_release);
  }
  return t;
}

inline State* get_state() {
  Slot* sl = tls_slot;
  if (!sl) {
    if (tls_dead) return nullptr;
    sl = make_slot();
  }
  if (!sl->s) {
    State* s = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mu);
    sl->s = s;
  }
  return sl->s;
}

}  // namespace detail

// Builds the global table. Optional for correctness (it is also built on first use).
inline void global_init() { detail::get_table(); }

// Releases the global table and the states of all threads. Call when all other threads that used the
// library have been joined or are idle. The library may be used afterwards.
inline void global_fini() { detail::release_all(); }

// Makes sure that the calling thread has a scratch state. Idempotent.
inline void thread_init() { detail::get_state(); }

// The state is kept for reuse; it is released when the thread ends or by global_fini().
inline void thread_fini() {}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  if (State* s = detail::get_state()) return detail::compute_with(s, detail::get_table(), x);
  // The thread is ending (its thread-local destructors have run): use a temporary state.
  State tmp;
  return detail::compute_with(&tmp, detail::get_table(), x);
}

}  // namespace tabkit

#endif
