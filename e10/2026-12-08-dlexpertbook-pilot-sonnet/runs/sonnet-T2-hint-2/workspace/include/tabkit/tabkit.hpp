// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Per-thread state is kept in a C++ thread_local holder (portable across threading APIs and OpenMP
// runtimes); it is created on first use and destroyed when the thread ends. All live states and the table
// are also registered, so global_fini() (and the end of the program or unloading of the library) can
// destroy those of threads that never end, such as idle workers of a runtime. Destroying states bumps an
// epoch, which tells the owning threads that their cached pointer is stale.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

struct Registry {
  std::mutex mu;
  std::unordered_set<State*> states;  // live states
  std::atomic<Table*> table{nullptr};
  std::atomic<unsigned long> epoch{0};

  // Caller holds mu.
  void destroy_all_locked() {
    delete table.exchange(nullptr);
    for (State* s : states) delete s;
    states.clear();
    epoch.fetch_add(1, std::memory_order_release);
  }
};

// Never destroyed, so threads that end late can still use it.
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Destroys whatever is left when the program ends or the library is unloaded.
struct Reaper {
  ~Reaper() {
    Registry& r = registry();
    std::lock_guard<std::mutex> lk(r.mu);
    r.destroy_all_locked();
  }
};
inline Reaper reaper;

struct Holder {
  State* state = nullptr;
  unsigned long epoch = 0;

  // Drops the state if it still exists (global_fini() may have destroyed it already).
  void release() {
    if (state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lk(r.mu);
    if (epoch == r.epoch.load(std::memory_order_relaxed) && r.states.erase(state)) delete state;
    state = nullptr;
  }
  ~Holder() { release(); }
};

inline Holder& holder() {
  thread_local Holder h;
  return h;
}

inline bool valid(const Holder& h) {
  return h.state != nullptr && h.epoch == registry().epoch.load(std::memory_order_acquire);
}

inline Table* ensure_table() {
  Registry& r = registry();
  Table* t = r.table.load(std::memory_order_acquire);
  if (t != nullptr) return t;
  std::lock_guard<std::mutex> lk(r.mu);
  t = r.table.load(std::memory_order_relaxed);
  if (t == nullptr) {
    t = new Table;
    r.table.store(t, std::memory_order_release);
  }
  return t;
}

inline State* ensure_state() {
  Holder& h = holder();
  if (valid(h)) return h.state;
  Registry& r = registry();
  std::lock_guard<std::mutex> lk(r.mu);
  h.state = new State;  // a stale pointer was destroyed by global_fini()
  h.epoch = r.epoch.load(std::memory_order_relaxed);
  r.states.insert(h.state);
  return h.state;
}

}  // namespace detail

// Builds the global table (if it does not exist). Call once, in main, before any other function.
inline void global_init() { (void)detail::reaper; detail::ensure_table(); }

// Destroys the global table and all scratch states. The library may be used again afterwards.
inline void global_fini() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lk(r.mu);
  r.destroy_all_locked();
}

// Builds the scratch state of the calling thread unless it has one already. Optional.
inline void thread_init() { detail::ensure_state(); }

// Releases the scratch state of the calling thread. Optional; a thread that ends releases it anyway.
inline void thread_fini() { detail::holder().release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  (void)detail::reaper;
  State* s = detail::ensure_state();
  Table* t = detail::ensure_table();
  return detail::compute_with(s, t, x);
}

}  // namespace tabkit

#endif
