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

// Hidden state: one table, and one scratch state per thread that calls compute(x). Every state is also
// kept in a registry, so that host_main_end() can release the states of threads that never end (pool
// workers). Nothing depends on a thread-exit hook; the hook only frees a state early.
// The registry is allocated with new and never deleted: threads may end after static destruction.
struct Registry {
  std::mutex m;  // protects states, and creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Trivial atomics: no destructor, valid during the whole life of the process.
inline std::atomic<long> generation{0};  // incremented by finalize()
inline std::atomic<const Table*> table{nullptr};

struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization

struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by finalize(); its address may be reused.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;
  }
};

inline const Table& ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table.store(t, std::memory_order_release);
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

// Releases all states and the table. Precondition: no other thread is inside the library.
inline void finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  delete table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace detail

// Hidden table and per-thread state; callable from any thread without further calls.
inline long compute(long x) {
  const Table& t = detail::ensure_table();
  return compute(detail::own_state(), t, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
// Per-thread calls are not needed: states are created at first use and kept for reuse.
inline void host_thread_begin() {}
inline void host_thread_end() {}
// Releases all states and the table; the library stays usable afterwards.
inline void host_main_end() { detail::finalize(); }

}  // namespace numkit

#endif
