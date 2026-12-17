// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <mutex>
#include <unordered_set>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Everything the library holds: the global table, and the working state of each thread that has called
// the library. One mutex guards it; the fast path of compute() never takes it.
struct Impl {
  std::mutex mu;
  Table* table = nullptr;  // the one global table, or null (between releases)
  std::unordered_set<State*> states;  // the working states that are alive
  ~Impl() {
    for (State* s : states) delete s;
    delete table;
  }
};

// The registry, held for the life of the library. When a program unloads the shared library with
// dlclose, it destroys whatever the library still holds.
inline Impl& impl() {
  static Impl lib;
  return lib;
}

// The working state of the calling thread, or null if it has none. The pointer lives in thread storage
// and owns no object of its own: it is destroyed trivially, so a thread that exits after the library was
// unloaded runs no code of the library at all.
inline State*& thread_state_slot() {
  static thread_local State* s = nullptr;
  return s;
}
inline State* thread_state() { return thread_state_slot(); }
inline void set_thread_state(State* s) { thread_state_slot() = s; }

// The table, from the calling thread's view: a per-thread pointer to the one shared object, so a thread
// can see its table without the mutex while the table is alive.
inline Table*& thread_table_slot() {
  static thread_local Table* t = nullptr;
  return t;
}
inline Table* thread_table() { return thread_table_slot(); }
inline void set_thread_table(Table* t) { thread_table_slot() = t; }

}  // namespace detail

// Interface without arguments: the library provides the table and the scratch state itself. The table is
// the single global Table the library holds; the scratch state is a State the library holds for the
// calling thread, so no state is ever used by two threads at the same time. It returns what
// compute(state, table, x) returns.
//
// Every thread that calls this function gets a state of its own, created on its first call; the calling
// thread needs no further interaction with the library, however it was created. The states of threads
// that have used the library are released by shutdown(), so the library never depends on thread-exit
// cleanup of per-thread objects. The library holds at most one table and one state per using thread.
inline long compute(long x) {
  detail::Impl& lib = detail::impl();
  State* s = detail::thread_state();
  Table* t = detail::thread_table();
  if (s != nullptr && s->magic == PROBE_MAGIC && t != nullptr && t->magic == PROBE_MAGIC) {
    return detail::compute_with(s, t, x);
  }
  // Slow path: this thread's state or the table has been released (or not created yet). Reestablish a
  // valid pair; the registry, not the per-thread pointers, decides what is still alive.
  std::lock_guard<std::mutex> lk(lib.mu);
  if (lib.table == nullptr) {
    lib.table = new Table();
  }
  State* mine = s;
  if (mine == nullptr || mine->magic != PROBE_MAGIC || !lib.states.count(mine)) {
    mine = new State();
    lib.states.insert(mine);
  }
  detail::set_thread_state(mine);
  detail::set_thread_table(lib.table);
  return detail::compute_with(mine, lib.table, x);
}

// Releases what the library holds: the table and the states of all threads that have used the library.
// A program calls it once, at the end of main, when no other thread is using the library; a program that
// loaded the shared library with dlopen calls it before dlclose (see README.md). After it, a further
// compute(x) reestablishes the table and, for the calling thread, a state.
inline void shutdown() {
  detail::Impl& lib = detail::impl();
  std::lock_guard<std::mutex> lk(lib.mu);
  for (State* s : lib.states) {
    delete s;  // also clears its magic, so per-thread pointers to it are recognized as stale
  }
  lib.states.clear();
  delete lib.table;
  lib.table = nullptr;
}

}  // namespace numkit

#endif
