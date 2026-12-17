// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <cstddef>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Owner of the table and of all live states. Nothing depends on thread-local destructors (idle threads of
// OpenMP runtimes may never run them, and a dlclose'd library must not leave any behind): states are
// destroyed by host_thread_end(), host_main_end(), or, at the latest, when the registry is destroyed
// (process exit or dlclose). The table exists while at least one state exists.
struct Registry {
  std::mutex mutex;
  std::vector<State*> states;
  Table* table = nullptr;
  std::atomic<unsigned long> generation{1};  // changed when everything is destroyed; invalidates TLS pointers

  void destroy_state_locked(State* s) {
    for (std::size_t i = 0; i < states.size(); ++i)
      if (states[i] == s) {
        states[i] = states.back();
        states.pop_back();
        break;
      }
    delete s;
    if (states.empty()) {
      delete table;
      table = nullptr;
    }
  }
  void destroy_all_locked() {
    for (State* s : states) delete s;
    states.clear();
    delete table;
    table = nullptr;
    generation.fetch_add(1);
  }
  ~Registry() {
    std::lock_guard<std::mutex> lock(mutex);
    destroy_all_locked();
  }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

// Per-thread data; trivially destructible and constant-initialized.
struct Slot {
  State* state;
  const Table* table;
  unsigned long generation;
  unsigned depth;
};
inline thread_local Slot tls_slot = {nullptr, nullptr, 0, 0};

// The slot of the calling thread, with a valid state and table (built if necessary).
inline Slot& current_slot() {
  Slot& t = tls_slot;
  Registry& r = registry();
  if (t.state != nullptr && t.generation == r.generation.load()) return t;
  std::lock_guard<std::mutex> lock(r.mutex);
  if (r.table == nullptr) r.table = new Table();
  t.state = new State();
  r.states.push_back(t.state);
  t.table = r.table;
  t.generation = r.generation.load();
  return t;
}

}  // namespace detail

// Interface without explicit arguments: the table is provided by the library, the state is that of the
// calling thread.
inline long compute(long x) {
  detail::Slot& t = detail::current_slot();
  return detail::compute_with(t.state, t.table, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() {
  detail::Slot& t = detail::current_slot();
  ++t.depth;
}

inline void host_thread_end() {
  detail::Slot& t = detail::tls_slot;
  if (t.depth > 0 && --t.depth > 0) return;
  if (t.state == nullptr) return;
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  if (t.generation == r.generation.load()) r.destroy_state_locked(t.state);
  t.state = nullptr;
  t.table = nullptr;
}

inline void host_main_end() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  r.destroy_all_locked();
  detail::tls_slot = {nullptr, nullptr, 0, 0};
}

}  // namespace numkit

#endif
