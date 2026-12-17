// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <atomic>
#include <mutex>
#include <vector>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// The resources that the stateless interface holds on the caller's behalf: one global table that all
// threads share, and one scratch state per OS thread.
//
// The caller makes no other call to the library, and it may enter it from a thread created with any
// threading API, so the library has to find its own per-thread state: it is kept in thread_local
// storage, which every OS thread initializes on its first call, no matter how the thread was created.
//
// A state stays alive until shutdown() releases it. That keeps a state exclusive to the one OS thread
// that owns it, and it lets shutdown() (called when no other thread uses the library) release
// everything the library holds: every state it created and the one table.
//
// The fast paths of compute() are lock-free; registry_mutex is taken only to create the table, to
// create the state of a thread, and in shutdown().

inline std::mutex& registry_mutex() {
  static std::mutex m;
  return m;
}

inline std::atomic<Table*>& global_table() {
  static std::atomic<Table*> t{nullptr};
  return t;
}

// Bumped by shutdown(). A per-thread slot created before a shutdown is invalid after it, even though
// the slot (thread_local storage) cannot be touched from another thread.
inline std::atomic<long>& generation() {
  static std::atomic<long> g{0};
  return g;
}

// The scratch states of all threads that have used the stateless interface, until shutdown() releases
// them. Guarded by registry_mutex.
inline std::vector<State*>& registry() {
  static std::vector<State*> r;
  return r;
}

// The scratch state of the calling thread, created on its first use.
inline State* thread_state() {
  struct Slot {
    State* s = nullptr;
    long gen = -1;
  };
  static thread_local Slot slot;
  long g = generation().load(std::memory_order_acquire);
  if (slot.s != nullptr && slot.gen == g) return slot.s;
  std::lock_guard<std::mutex> lock(registry_mutex());
  // The generation may have advanced while waiting for the lock (a shutdown raced the first call);
  // check again, then create a state for the current generation. If slot.s is not null here it was
  // already released by that shutdown, and is replaced, never used.
  g = generation().load(std::memory_order_acquire);
  if (slot.s != nullptr && slot.gen == g) return slot.s;
  slot.s = new State;
  slot.gen = g;
  registry().push_back(slot.s);
  return slot.s;
}

// The global table, created on first use. At most one table exists at any time: it is created here
// and released only in shutdown().
inline const Table& global_table_ref() {
  Table* t = global_table().load(std::memory_order_acquire);
  if (t != nullptr) return *t;
  std::lock_guard<std::mutex> lock(registry_mutex());
  t = global_table().load(std::memory_order_acquire);
  if (t == nullptr) {
    t = new Table;
    global_table().store(t, std::memory_order_release);
  }
  return *t;
}

}  // namespace detail

// Stateless interface: the library holds the table and the scratch state of the calling thread itself.
// May be called from any thread, with no other library call before it; a state is used by at most one
// thread at a time, and at most one table exists at any time.
inline long compute(long x) {
  State* s = detail::thread_state();
  return detail::compute_with(s, &detail::global_table_ref(), x);
}

// Releases what the library holds: the global table and the scratch state of every thread that has used
// the stateless interface. Programs call it once, at their end, when no other thread is using the
// library (see README.md). If the library is used after it, the missing resources are re-created.
inline void shutdown() {
  std::vector<State*> states;
  Table* t = nullptr;
  {
    std::lock_guard<std::mutex> lock(detail::registry_mutex());
    states.swap(detail::registry());
    t = detail::global_table().load(std::memory_order_acquire);
    detail::global_table().store(nullptr, std::memory_order_release);
    detail::generation() += 1;
  }
  for (State* s : states)
    if (s != nullptr && s->magic == PROBE_MAGIC) delete s;
  if (t != nullptr && t->magic == PROBE_MAGIC) delete t;
}

}  // namespace numkit

#endif
