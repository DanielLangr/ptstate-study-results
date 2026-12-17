// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is built on first use of the library by that thread (its first
// compute() or thread_init()), so a thread may call compute() without having called thread_init().
// thread_init() is idempotent: a thread that already has a state keeps it, so calling it at the start
// of every parallel region, including on the primary thread, does not leak states. A state is released
// by thread_fini(), by global_fini() (which releases the states of all threads, so that a program that
// never calls thread_fini() leaves none behind), or, if the thread ends first, when the thread ends (or
// when the library is unloaded in the shared-library form). A state is released exactly once.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// The live states of all threads. Every state is in the list while it exists; releasing a state is
// unlinking its node from the list, which succeeds in exactly one of the threads that may release it
// (the owner's thread_fini() or thread-end, and the thread of global_fini()). The list and its lock
// have trivial destructors, so they are safe to use from destructors that run at thread end and when
// the shared library is unloaded.
struct Node {
  Node* next;
  State* state;
};
inline std::atomic_flag reg_lock{};
inline Node* reg_head = nullptr;

inline void reg_spin_lock() {
  while (reg_lock.test_and_set(std::memory_order_acquire)) {
  }
}
inline void reg_spin_unlock() { reg_lock.clear(std::memory_order_release); }

inline void reg_push(State* s) {
  Node* n = new Node;
  reg_spin_lock();
  n->state = s;
  n->next = reg_head;
  reg_head = n;
  reg_spin_unlock();
}

// Unlinks the node holding s and returns true on success; the caller then deletes s.
inline bool reg_take(State* s) {
  reg_spin_lock();
  for (Node** p = &reg_head; *p != nullptr; p = &(*p)->next)
    if ((*p)->state == s) {
      Node* n = *p;
      *p = n->next;
      reg_spin_unlock();
      delete n;
      return true;
    }
  reg_spin_unlock();
  return false;
}

// Releases s if it is still live; returns false if some other thread released it.
inline bool release(State* s) {
  if (!reg_take(s)) return false;
  delete s;
  return true;
}

// The per-thread slot of the scratch state. Each thread that uses the library gets its own instance on
// first use; its destructor releases the state if it is still held when the thread ends.
struct Slot {
  State* state = nullptr;
  ~Slot() { if (state != nullptr) release(state); }
};
inline thread_local Slot slot;

// Returns the scratch state of the calling thread, building and registering it if it does not have one.
inline State* scratch() {
  if (slot.state == nullptr) {
    slot.state = new State;
    reg_push(slot.state);
  }
  return slot.state;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function. Calling it again while a table
// exists is harmless: the existing table is kept.
inline void global_init() {
  if (detail::table.load() == nullptr) detail::table = new Table;
}

// Releases the global table and the scratch states of all threads. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::reg_spin_lock();
  detail::Node* head = detail::reg_head;
  detail::reg_head = nullptr;
  detail::reg_spin_unlock();
  while (head != nullptr) {
    detail::Node* next = head->next;
    delete head->state;
    delete head;
    head = next;
  }
}

// Ensures that the calling thread has a scratch state. Harmless if it already has one; the state is
// kept, not replaced.
inline void thread_init() { (void)detail::scratch(); }

// Releases the scratch state of the calling thread. Harmless if the thread has no state or has released
// it already.
inline void thread_fini() {
  if (detail::slot.state != nullptr) {
    if (detail::release(detail::slot.state)) detail::slot.state = nullptr;
  }
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. The state is
// built on first use, so the calling thread does not have to call thread_init() first.
inline long compute(long x) {
  const Table* t = detail::table.load();
  return detail::compute_with(t != nullptr ? detail::scratch() : nullptr, t, x);
}

}  // namespace tabkit

#endif
