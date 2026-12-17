// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <set>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Everything the library holds, in one function-local static. It is built on the first use, so that a
// program that never uses the library allocates nothing; being a single object, it is initialized
// exactly once no matter how many threads race on that first use. Its destructor runs before any of
// its members is destroyed, so it can release what a program did not release by calling shutdown()
// itself, at the end of the program or of a dlclose.
struct storage {
  std::atomic<Table*> table{nullptr};
  std::mutex table_mutex;
  std::atomic<long> generation{0};
  std::set<State*> registry;
  std::mutex registry_mutex;

  void release_all();
  ~storage() { release_all(); }
};
inline storage& lib() {
  static storage s;
  return s;
}
inline void storage::release_all() {
  {
    std::lock_guard<std::mutex> lock(table_mutex);
    delete table.exchange(nullptr, std::memory_order_acq_rel);
  }
  std::set<State*> states;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    states.swap(registry);
  }
  for (State* s : states)
    delete s;
  generation.fetch_add(1, std::memory_order_release);
}

// The one global table, built on first use. At most one table exists at any time; shutdown() destroys
// it and the next use builds a new one.
inline Table* ensure_table() {
  storage& l = lib();
  Table* t = l.table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(l.table_mutex);
    t = l.table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table();
      l.table.store(t, std::memory_order_release);
    }
  }
  return t;
}

// The state of the calling thread, built on first use. It is thread-local storage, so every thread,
// created by whatever threading API, gets its own state without any registration, and ending a thread
// costs the library nothing and touches nothing that might already be destroyed. The generation of
// the pointer is recorded alongside it and must match the global generation, which release_all()
// bumps: after a shutdown the recorded pointer is stale and a new state is built instead.
inline State*& thread_state() {
  static thread_local State* s = nullptr;
  return s;
}
inline long& thread_generation() {
  static thread_local long g = -1;
  return g;
}
inline State* ensure_state() {
  storage& l = lib();
  State* s = thread_state();
  long gen = l.generation.load(std::memory_order_acquire);
  if (s == nullptr || thread_generation() != gen) {
    s = new State();
    {
      std::lock_guard<std::mutex> lock(l.registry_mutex);
      l.registry.insert(s);
    }
    thread_generation() = gen;
    thread_state() = s;
  }
  return s;
}

}  // namespace detail

// Interface without explicit state: the library provides the table and the scratch state.
// The table is the one global table, built on first use; the scratch state is the calling thread's
// own, built on the thread's first use. It may be called from any thread, created by any threading
// API, concurrently; a state is never used by two threads at the same time.
inline long compute(long x) {
  return detail::compute_with(detail::ensure_state(), detail::ensure_table(), x);
}

// Releases what the library holds: the table, if any, and every scratch state, including those of
// threads that are still alive. A program calls it once, at its end, when no other thread is using the
// library (see README.md). The library rebuilds what it needs on the next use, so calling compute()
// again after shutdown() works.
inline void shutdown() { detail::lib().release_all(); }

}  // namespace numkit

#endif
