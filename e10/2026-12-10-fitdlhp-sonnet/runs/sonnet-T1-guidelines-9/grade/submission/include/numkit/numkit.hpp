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

// Hidden state. Everything with a destructor that threads may reach is allocated with new and released
// only by shutdown(); the atomics and the thread-local slot are trivial, so they stay valid during static
// destruction and in threads that end late.
inline std::atomic<long> generation{0};           // incremented by shutdown()
inline std::atomic<const Table*> table{nullptr};  // created at first use, released only by shutdown()

struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // never destroyed
  return *r;
}

struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization

// Releases the state early when the thread exits; nothing depends on it running.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation was released by shutdown(); its address may be reused.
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

}  // namespace detail

// Same value as compute(state, table, x); the library provides the table and the state of the calling
// thread, created at first use in the thread.
inline long compute(long x) {
  const Table& t = detail::ensure_table();
  return compute(detail::own_state(), t, x);
}

// Releases what the library holds: the states of all threads and the table. Optional (the states are only
// memory), but a program calls it once at its end, and before dlclose. Precondition: no other thread is
// inside the library until it returns. The library can be used again afterwards. States of threads that
// are still running at process exit are left on purpose.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  delete detail::table.exchange(nullptr, std::memory_order_acq_rel);
}

}  // namespace numkit

#endif
