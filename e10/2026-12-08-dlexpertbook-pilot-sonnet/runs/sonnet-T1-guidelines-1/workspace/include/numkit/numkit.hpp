// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Hidden state: the table and the states are owned by the library; every state is reachable from the registry,
// and host_main_end() releases all of them. Everything with a destructor that threads may reach is allocated
// with new and never deleted (no destruction during static destruction).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<long> generation{0};               // incremented by host_main_end()
inline std::atomic<const Table*> table_ptr{nullptr};  // created at first use, released by host_main_end()

// Slot of trivial type with constant initialization: usable at any time, also late in thread exit.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state early when the OS thread exits; nothing but memory depends on it.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by host_main_end(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0) delete slot.state;
    slot.state = nullptr;
  }
};

inline const Table& ensure_table() {
  const Table* t = table_ptr.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table_ptr.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table_ptr.store(t, std::memory_order_release);
    }
  }
  return *t;
}

inline State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

}  // namespace detail

// Interface with hidden state: the library provides the table and the state of the calling thread.
// May be called from any thread.
inline long compute(long x) {
  const Table& t = detail::ensure_table();
  return compute(detail::own_state(), t, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
// States stay with their threads between regions and tasks, so these two do nothing.
inline void host_thread_begin() {}
inline void host_thread_end() {}

// Releases all states and the table. Precondition (README): no other thread is inside the library until it
// returns. The library can be used again afterwards.
inline void host_main_end() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table_ptr.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
