// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Design: every thread that calls compute() gets a record (registered in a global list) that owns the
// thread's scratch state. The state is built on first use, so programs need no per-thread calls. The
// per-thread calls of older programs only adjust a nesting depth: thread_init() makes sure the state exists
// and thread_fini() destroys it when the depth drops to zero, so unbalanced-looking use (a thread that is
// initialized already calling thread_init()/thread_fini()) neither leaks nor loses the state.
// A state is destroyed when its thread ends (thread-local guard), by thread_fini(), or by global_fini() /
// at program end for threads that are still alive (idle workers of a runtime). The table is built on
// first use too, so the library also works after global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

struct Rec {
  std::atomic<State*> state{nullptr};
  long depth = 0;
  Rec* prev = nullptr;
  Rec* next = nullptr;
};

struct Registry {
  std::mutex mu;
  Rec* head = nullptr;
  std::atomic<Table*> table{nullptr};
};

inline Registry registry;

inline thread_local Rec* tls_rec = nullptr;
inline thread_local bool tls_dead = false;  // the thread-local guard has run: the thread is ending

inline void destroy_state(Rec* r) { delete r->state.exchange(nullptr); }

inline Table* ensure_table() {
  Table* t = registry.table.load(std::memory_order_acquire);
  if (t != nullptr) return t;
  std::lock_guard<std::mutex> lk(registry.mu);
  t = registry.table.load(std::memory_order_relaxed);
  if (t == nullptr) {
    t = new Table;
    registry.table.store(t, std::memory_order_release);
  }
  return t;
}

// Destroys the table and the states of all threads. Threads that use the library later rebuild them.
inline void shutdown() {
  std::lock_guard<std::mutex> lk(registry.mu);
  for (Rec* r = registry.head; r != nullptr; r = r->next) destroy_state(r);
  delete registry.table.exchange(nullptr);
}

// Destroys the record of a thread when the thread ends.
struct Guard {
  Rec* rec = nullptr;
  void touch() {}
  ~Guard() {
    tls_dead = true;
    Rec* r = rec;
    if (r == nullptr) return;
    {
      std::lock_guard<std::mutex> lk(registry.mu);
      destroy_state(r);
      if (r->prev != nullptr) r->prev->next = r->next; else registry.head = r->next;
      if (r->next != nullptr) r->next->prev = r->prev;
    }
    tls_rec = nullptr;
    delete r;
  }
};
inline thread_local Guard tls_guard;

// Runs shutdown() when the program ends or the shared library is unloaded.
struct Teardown {
  ~Teardown() { shutdown(); }
};
inline Teardown teardown;

// The record of the calling thread, or nullptr if the thread is ending.
inline Rec* my_rec() {
  if (tls_rec != nullptr) return tls_rec;
  if (tls_dead) return nullptr;
  tls_guard.touch();  // registers the thread-local destructor
  Rec* r = new Rec;
  {
    std::lock_guard<std::mutex> lk(registry.mu);
    r->next = registry.head;
    if (registry.head != nullptr) registry.head->prev = r;
    registry.head = r;
  }
  tls_guard.rec = r;
  tls_rec = r;
  return r;
}

inline State* my_state(Rec* r) {
  State* s = r->state.load(std::memory_order_acquire);
  if (s != nullptr) return s;
  s = new State;
  std::lock_guard<std::mutex> lk(registry.mu);
  r->state.store(s, std::memory_order_release);
  return s;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of all threads. Call once, at the end of main.
inline void global_fini() { detail::shutdown(); }

// Builds the scratch state of the calling thread (optional; compute() builds it on demand).
inline void thread_init() {
  detail::Rec* r = detail::my_rec();
  if (r == nullptr) return;
  ++r->depth;
  detail::my_state(r);
}

// Releases the scratch state of the calling thread when the matching thread_init() calls are all undone
// (optional).
inline void thread_fini() {
  detail::Rec* r = detail::tls_rec;
  if (r == nullptr) return;
  if (r->depth > 0) --r->depth;
  if (r->depth == 0) {
    std::lock_guard<std::mutex> lk(detail::registry.mu);
    detail::destroy_state(r);
  }
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  Table* t = detail::ensure_table();
  detail::Rec* r = detail::my_rec();
  if (r == nullptr) {  // the thread is ending and its record is gone: use a temporary state
    State tmp;
    return detail::compute_with(&tmp, t, x);
  }
  return detail::compute_with(detail::my_state(r), t, x);
}

}  // namespace tabkit

#endif
