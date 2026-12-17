// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Usage:
//   - global_init() once, in main, before any other function of the library. It builds the table and
//     arms the cleanup that runs when the process ends (or, for the shared library, when it is
//     unloaded). A program that never calls global_init() still works: the table is built on demand
//     by the first compute().
//   - compute() from any thread, without any per-thread calls. Each thread gets its scratch state
//     built at its first use, reuses it from call to call, and it is destroyed when the thread ends.
//     The same holds for the threads and tasks of runtimes such as OpenMP, oneTBB, std::async, or
//     the parallel algorithms of the standard library, whose worker threads the program cannot join.
//   - thread_init() and thread_fini() are optional for new programs and keep their old meaning for
//     existing ones: build / release the scratch state of the calling thread. Both are idempotent
//     and safe on a thread that is initialized already, so existing programs that call them in every
//     parallel region (also in the primary thread) keep working and no longer lose their state.
//   - global_fini() once, at the end of main, when every other thread that uses the library has
//     been joined or is an idle worker of a runtime: it releases every scratch state and the table.
//     The library may be used again afterwards. A program that cannot guarantee this at the end of
//     main does not call global_fini(); the remaining states and the table are then released when
//     the process ends (or, for the shared library, when it is unloaded with dlclose()).
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

#include <sys/syscall.h>
#include <unistd.h>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The lock of the slot registry (below). A plain atomic flag with no constructor and no destructor:
// the cleanup of a thread runs in the destructor of a thread-local object of the library, and that
// code must be able to lock without touching a lock object with a dynamic lifetime, no matter when
// and where the thread ends.
inline std::atomic<int> lock_flag{0};
inline void lock() {
  int expected = 0;
  while (!lock_flag.compare_exchange_weak(expected, 1, std::memory_order_acquire,
                                          std::memory_order_relaxed)) {
    std::this_thread::yield();
  }
}
inline void unlock() { lock_flag.store(0, std::memory_order_release); }

// The record of one thread that uses the library: its scratch state, and the place in the registry
// that makes the state visible to global_fini() and to the exit-time cleanup. The slot is
// heap-allocated once per such thread; the owning thread keeps the pointer in its thread-local
// object. A slot is deleted only by its owning thread (in its exit-time cleanup), never by the
// global walks, so a walk can destroy the state of a thread that is still alive without leaving a
// dangling pointer in it: the thread sees a null state and builds a new one on its next call.
struct Slot {
  std::atomic<State*> state{nullptr};
};

// The global table. At most one table exists at any time; it is built by global_init() or on demand
// by compute() and released by global_fini() or by the exit-time cleanup.
inline std::atomic<Table*> table{nullptr};

// Builds the table, if there is none. Caller holds the lock.
inline Table* ensure_table_locked() {
  Table* t = table.load();
  if (t == nullptr) {
    t = new Table;
    table.store(t);
  }
  return t;
}

// Releases the state of every slot in the registry and the table. Idempotent.
inline void release_all();

// The registry of all slots, and the cleanup that runs when the last use of the library is over.
// The object is constructed at the first use of the library (every function below names it), so its
// destructor runs when the process ends, and, for the shared library, when the library is unloaded
// with dlclose(). The destructor releases every state that is still alive (the threads that own
// them have ended, been joined, or are idle workers of a runtime) and the table, so that no state
// and no table is left behind whether or not global_fini() has been called.
struct Control {
  std::vector<Slot*> slot_list;  // all live slots; touched only while the lock is held
  ~Control() { release_all(); }
};
inline Control control;

inline void release_all() {
  lock();
  for (Slot* slot : control.slot_list) {
    State* s = slot->state.exchange(nullptr);
    if (s != nullptr) delete s;
  }
  Table* t = table.exchange(nullptr);
  unlock();
  if (t != nullptr) delete t;
}

// The thread-local record of the calling thread. Its destructor runs when the thread ends (and
// never earlier) and releases what the thread left in the library; a thread that never used the
// library has slot == nullptr and the destructor does nothing, without taking the lock.
struct Tls {
  Slot* slot = nullptr;
  ~Tls() {
    Slot* slot = this->slot;
    if (slot == nullptr) return;
    lock();
    for (std::size_t i = 0; i < control.slot_list.size(); ++i) {
      if (control.slot_list[i] == slot) {
        State* s = slot->state.exchange(nullptr);
        if (s != nullptr) delete s;
        control.slot_list[i] = control.slot_list.back();
        control.slot_list.pop_back();
        delete slot;
        break;
      }
    }
    this->slot = nullptr;
    unlock();
  }
};
inline thread_local Tls tls;

// The slot of the calling thread, created and registered in the first function of the library that
// the thread runs. Caller holds the lock.
inline Slot* ensure_slot_locked() {
  Slot* slot = tls.slot;
  if (slot == nullptr) {
    slot = new Slot;
    control.slot_list.push_back(slot);
    tls.slot = slot;
  }
  return slot;
}

// The scratch state of the calling thread, built on demand. A state is built at most once per
// thread, per period in which the thread uses the library, and is never used by another thread.
inline State* ensure_state() {
  Slot* slot = tls.slot;
  if (slot == nullptr) {
    lock();
    slot = ensure_slot_locked();
    unlock();
  }
  State* s = slot->state.load();
  if (s == nullptr) {
    s = new State;
    slot->state.store(s);
  }
  return s;
}

}  // namespace detail

// Builds the table and arms the exit-time cleanup. Call once, in main, before any other function of
// the library.
inline void global_init() {
  (void)detail::control;  // construct it, so its exit-time cleanup runs when the program ends
  detail::lock();
  detail::ensure_table_locked();
  detail::unlock();
}

// Releases the table and the state of every thread, under the contract that every other thread that
// uses the library has been joined or is an idle worker of a runtime. The library may be used again
// afterwards; the table and the states are then rebuilt on demand.
inline void global_fini() { detail::release_all(); }

// Builds the scratch state of the calling thread, if it has none. Idempotent: a thread that is
// initialized already keeps its state.
inline void thread_init() { (void)detail::ensure_state(); }

// Releases the scratch state of the calling thread, if it has one. Idempotent: safe on a thread
// that is not initialized.
inline void thread_fini() {
  detail::Slot* slot = detail::tls.slot;
  if (slot == nullptr) return;
  State* s = slot->state.exchange(nullptr);
  if (s != nullptr) delete s;
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. May be
// called from any thread, also concurrently, without any per-thread calls.
inline long compute(long x) {
  (void)detail::control;  // construct it, so its exit-time cleanup runs when the program ends
  detail::Slot* slot = detail::tls.slot;
  State* s = (slot != nullptr) ? slot->state.load() : nullptr;
  Table* t = detail::table.load();
  if (s != nullptr && t != nullptr) return detail::compute_with(s, t, x);
  s = detail::ensure_state();
  detail::lock();
  t = detail::ensure_table_locked();
  detail::unlock();
  return detail::compute_with(s, t, x);
}

}  // namespace tabkit

#endif
