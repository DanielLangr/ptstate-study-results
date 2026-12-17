// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Owner of the table and of all live states. The table exists exactly while at least one state exists.
struct Registry {
  std::mutex mutex;
  std::unordered_set<State*> live;
  std::atomic<Table*> table{nullptr};
  std::atomic<unsigned long> generation{0};

  State* acquire() {
    std::lock_guard<std::mutex> lock(mutex);
    if (table.load(std::memory_order_relaxed) == nullptr) table.store(new Table, std::memory_order_release);
    State* s = new State;
    live.insert(s);
    return s;
  }

  // Destroys one state, or all states if s is null; the table goes with the last state.
  void release(State* s) {
    std::lock_guard<std::mutex> lock(mutex);
    if (s != nullptr) {
      if (live.erase(s)) delete s;
    } else {
      for (State* p : live) delete p;
      live.clear();
      generation.fetch_add(1, std::memory_order_acq_rel);
    }
    if (live.empty()) {
      delete table.load(std::memory_order_relaxed);
      table.store(nullptr, std::memory_order_release);
    }
  }

  ~Registry() { release(nullptr); }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

// Trivially destructible: needs no thread-exit registration, so it does not pin a dlopen'ed library.
struct Slot {
  State* state;
  unsigned long generation;
};
inline thread_local constinit Slot slot{nullptr, 0};

}  // namespace detail

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() {}

// The state of the calling thread is destroyed when its use of the library ends.
inline void host_thread_end() {
  detail::Slot& sl = detail::slot;
  State* s = sl.state;
  sl.state = nullptr;
  detail::Registry& r = detail::registry();
  if (s != nullptr && sl.generation == r.generation.load(std::memory_order_acquire)) r.release(s);
}

// Destroys what is left (states of threads that never ended) and the table. Later use rebuilds them.
inline void host_main_end() {
  detail::slot.state = nullptr;
  detail::registry().release(nullptr);
}

// Interface without arguments: the table is global, the state belongs to the calling thread.
inline long compute(long x) {
  detail::Registry& r = detail::registry();
  detail::Slot& sl = detail::slot;
  const unsigned long gen = r.generation.load(std::memory_order_acquire);
  if (sl.state == nullptr || sl.generation != gen) {
    sl.generation = gen;
    sl.state = r.acquire();
  }
  return detail::compute_with(sl.state, r.table.load(std::memory_order_acquire), x);
}

}  // namespace numkit

#endif
