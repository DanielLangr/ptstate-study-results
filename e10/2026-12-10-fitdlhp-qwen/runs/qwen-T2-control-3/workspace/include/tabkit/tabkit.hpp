// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Programs may use the library in two ways:
//   - with per-thread calls: every thread that calls compute() calls thread_init() before its first
//     compute() and thread_fini() when it no longer uses the library;
//   - without per-thread calls: global_init() at the start of main and global_fini() at its end, and
//     compute() from any thread, at any time.
// In the second case the library keeps the scratch state of each thread itself: it is created when the
// thread first computes and is released when the thread exits or when global_fini() runs, whichever
// comes first.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <cstddef>
#include <mutex>
#include <pthread.h>
#include <vector>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};
inline thread_local State* scratch = nullptr;

// One control block per live state. It records which of the two places that release a state -- the
// thread-exit cleanup and global_fini() -- actually releases it, so a state is never released twice.
// All access to the slots, and to a slot after it has been claimed for release, happens under slots_mu.
struct Slot {
  bool released = false;
  State* s = nullptr;
};
inline std::mutex slots_mu;
inline std::vector<Slot*> slots;

// Scratch state is also released automatically when the owning thread exits. The key exists only
// between global_init() and global_fini(), so no release is ever attempted after a program has
// unloaded the shared library form of the library.
inline pthread_key_t key{0};
inline std::atomic<bool> key_active{false};

// Claims the slot (exactly once) and, if the claim succeeds, releases its state. The caller must not
// hold slots_mu.
inline void release_slot(Slot* slot) {
  std::lock_guard<std::mutex> lk(slots_mu);
  if (slot->released) return;
  slot->released = true;
  for (std::size_t i = 0; i < slots.size(); ++i)  // no-op if the slot has been moved to global_fini()
    if (slots[i] == slot) {
      slots[i] = slots.back();
      slots.pop_back();
      break;
    }
  delete slot->s;
  delete slot;
}

inline void release_at_exit(void* p) { release_slot(static_cast<Slot*>(p)); }

// Builds the scratch state of the calling thread and makes sure it is released when the thread exits
// or when global_fini() runs. The calling thread must hold no state.
inline State* create_state() {
  State* s = new State;
  Slot* slot = new Slot;
  slot->s = s;
  {
    std::lock_guard<std::mutex> lk(slots_mu);
    slots.push_back(slot);
  }
  scratch = s;
  if (key_active.load(std::memory_order_acquire)) pthread_setspecific(key, slot);
  return s;
}

// Releases the state of the calling thread, if it has one.
inline void release_scratch() {
  State* s = scratch;
  if (s == nullptr) return;
  if (key_active.load(std::memory_order_acquire)) pthread_setspecific(key, nullptr);
  scratch = nullptr;
  Slot* mine = nullptr;
  {
    std::lock_guard<std::mutex> lk(slots_mu);
    for (Slot* slot : slots)
      if (slot->s == s) {
        mine = slot;
        break;
      }
  }
  if (mine != nullptr) release_slot(mine);
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  if (detail::key_active.exchange(false, std::memory_order_relaxed))
    pthread_key_delete(detail::key);
  detail::table = new Table;
  if (pthread_key_create(&detail::key, detail::release_at_exit) == 0)
    detail::key_active.store(true, std::memory_order_release);
}

// Releases the global table and every scratch state that is still alive. Call once, at the end of
// main.
inline void global_fini() {
  detail::release_scratch();  // the state of the calling thread, if it has one
  if (detail::key_active.exchange(false, std::memory_order_acq_rel))
    pthread_key_delete(detail::key);
  std::vector<detail::Slot*> rest;
  {
    std::lock_guard<std::mutex> lk(detail::slots_mu);
    rest.swap(detail::slots);
  }
  for (detail::Slot* slot : rest) detail::release_slot(slot);
  delete detail::table.exchange(nullptr);
}

// Builds the scratch state of the calling thread. Calling this on a thread that has a state already
// (from an earlier thread_init() or from the first compute()) changes nothing and releases nothing.
inline void thread_init() {
  if (detail::scratch == nullptr) detail::create_state();
}

// Releases the scratch state of the calling thread. Calling this on a thread that has no state changes
// nothing.
inline void thread_fini() { detail::release_scratch(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. The scratch
// state is created when the thread first computes, so a thread that never calls thread_init() works
// just as well as one that does.
inline long compute(long x) {
  Table* t = detail::table;
  if (t == nullptr) return detail::compute_with(nullptr, nullptr, x);
  if (detail::scratch == nullptr) detail::create_state();
  return detail::compute_with(detail::scratch, t, x);
}

}  // namespace tabkit

#endif
