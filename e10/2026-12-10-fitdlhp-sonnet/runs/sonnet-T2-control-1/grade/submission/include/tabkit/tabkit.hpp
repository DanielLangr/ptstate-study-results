// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// Every state that exists is owned by the registry; the epoch changes whenever the registry releases all
// states at once (global_fini), which invalidates the pointers cached by threads. The registry is never
// destroyed, so threads that end after main still find it.
struct Registry {
  std::mutex m;
  std::unordered_set<State*> live;
  std::atomic<unsigned long> epoch{0};
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache of the thread's state. Its destructor releases the state when the thread ends.
struct Slot {
  State* s = nullptr;
  unsigned long epoch = 0;
  void release() {
    if (s == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> g(r.m);
    if (epoch == r.epoch.load() && r.live.erase(s)) delete s;
    s = nullptr;
  }
  ~Slot() { release(); }
};
inline thread_local Slot slot;

// The state of the calling thread; it is created on first use.
inline State* current() {
  Registry& r = registry();
  Slot& sl = slot;
  if (sl.s != nullptr && sl.epoch == r.epoch.load(std::memory_order_acquire)) return sl.s;
  std::lock_guard<std::mutex> g(r.m);
  sl.s = new State;
  sl.epoch = r.epoch.load();
  r.live.insert(sl.s);
  return sl.s;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { delete detail::table.exchange(new Table); }

// Releases the global table and all states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> g(r.m);
  for (State* s : r.live) delete s;
  r.live.clear();
  r.epoch.fetch_add(1, std::memory_order_release);
}

// Optional: the state of the calling thread is created on demand. Does nothing if it exists already.
inline void thread_init() {
  if (detail::table.load() != nullptr) detail::current();
}

// Optional: releases the state of the calling thread early; a later compute() creates a new one.
inline void thread_fini() { detail::slot.release(); }

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  Table* t = detail::table.load();
  return detail::compute_with(t ? detail::current() : nullptr, t, x);
}

}  // namespace tabkit

#endif
