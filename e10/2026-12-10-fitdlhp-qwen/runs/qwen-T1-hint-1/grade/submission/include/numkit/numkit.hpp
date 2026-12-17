// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace numkit {

namespace detail {

// --- The global table. There is at most one at any time: it is created on first use and released by
// shutdown(). The atomic pointer + a construction mutex give thread-safe lazy creation; the table is
// immutable after construction, so the reads of it in compute() are safe without a lock.

inline std::atomic<Table*>& table_ptr() {
  static std::atomic<Table*> p{nullptr};
  return p;
}
inline std::mutex& table_mutex() {
  static std::mutex m;
  return m;
}

inline Table& table() {
  Table* t = table_ptr().load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(table_mutex());
    t = table_ptr().load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table();
      table_ptr().store(t, std::memory_order_release);
    }
  }
  return *t;
}

inline void release_table() {
  Table* t = table_ptr().exchange(nullptr, std::memory_order_acq_rel);
  delete t;
}

// --- The scratch state. There is one per thread: a thread_local box holds it, so a state is never used
// by two threads at the same time. All live states are also tracked in a registry (mutex-protected), so
// shutdown() can release every state -- including those of threads that are still alive but no longer use
// the library -- leaving the library holding nothing. A state is freed exactly once: whichever of
// shutdown() or the owning thread's exit removes it from the registry frees it.

inline std::mutex& state_mutex() {
  static std::mutex m;
  return m;
}
inline std::unordered_set<State*>& registry() {
  static std::unordered_set<State*> r;
  return r;
}

struct state_box {
  State* s = nullptr;
  state_box() = default;
  ~state_box() {
    if (s == nullptr) return;
    State* p = s;
    s = nullptr;
    std::lock_guard<std::mutex> lock(state_mutex());
    if (registry().erase(p) != 0) delete p;  // not already released by shutdown()
  }
  state_box(const state_box&) = delete;
  state_box& operator=(const state_box&) = delete;
};

inline state_box& this_box() {
  thread_local state_box box;
  return box;
}

inline State& state() {
  state_box& box = this_box();
  if (box.s == nullptr) {
    State* s = new State();
    {
      std::lock_guard<std::mutex> lock(state_mutex());
      registry().insert(s);
    }
    box.s = s;
  }
  return *box.s;
}

inline void release_all_states() {
  std::lock_guard<std::mutex> lock(state_mutex());
  for (State* s : registry()) delete s;
  registry().clear();
}

}  // namespace detail

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface without explicit state: the library provides the global table and a scratch state for the
// calling thread. It returns the same value as the explicit-state overload.
inline long compute(long x) { return detail::compute_with(&detail::state(), &detail::table(), x); }

// Releases everything the library holds: the global table and every scratch state, including those of
// threads that are still alive but no longer use the library. Programs call it once, at their end, when no
// other thread is using the library (see README.md).
inline void shutdown() { detail::release_all_states(); detail::release_table(); }

}  // namespace numkit

#endif
