// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

namespace detail {

// Process-wide owner of the table and of all states. Idle states wait in a free list; a thread takes one on
// its first use and gives it back when its use ends (host_thread_end) or the thread exits.
struct Registry {
  std::mutex mu;
  std::vector<State*> idle;
  Table* table = nullptr;
  long live = 0;  // states that exist (idle or in use)
  bool dead = false;

  State* acquire(const Table*& t) {
    std::lock_guard<std::mutex> lock(mu);
    if (idle.empty()) {
      if (table == nullptr) table = new Table();
      idle.push_back(new State());
      ++live;
    }
    State* s = idle.back();
    idle.pop_back();
    t = table;
    return s;
  }

  void drop_table_if_unused() {  // caller holds mu
    if (live == 0 && table != nullptr) {
      delete table;
      table = nullptr;
    }
  }

  void release(State* s) {
    std::lock_guard<std::mutex> lock(mu);
    if (dead) {
      delete s;
      --live;
      drop_table_if_unused();
    } else {
      idle.push_back(s);
    }
  }

  // Destroys all idle states, and the table if no state is in use. Later use rebuilds them.
  void trim() {
    std::lock_guard<std::mutex> lock(mu);
    for (State* s : idle) delete s;
    live -= static_cast<long>(idle.size());
    idle.clear();
    drop_table_if_unused();
  }

  ~Registry() {
    trim();
    std::lock_guard<std::mutex> lock(mu);
    dead = true;
  }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

// Per-thread slot. Its destructor returns the state if the thread ends without host_thread_end().
struct Slot {
  State* state = nullptr;
  const Table* table = nullptr;
  void give_back() {
    if (state != nullptr) {
      State* s = state;
      state = nullptr;
      table = nullptr;
      registry().release(s);
    }
  }
  ~Slot() { give_back(); }
};

inline Slot& slot() {
  thread_local Slot s;
  return s;
}

}  // namespace detail

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface without arguments: the table is the library's, the state is the calling thread's.
inline long compute(long x) {
  detail::Slot& s = detail::slot();
  if (s.state == nullptr) s.state = detail::registry().acquire(s.table);
  return detail::compute_with(s.state, s.table, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() {}
inline void host_thread_end() { detail::slot().give_back(); }
inline void host_main_end() { detail::registry().trim(); }

}  // namespace numkit

#endif
