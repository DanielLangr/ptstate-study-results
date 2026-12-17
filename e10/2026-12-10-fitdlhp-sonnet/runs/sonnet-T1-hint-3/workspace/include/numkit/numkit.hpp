// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Process-wide registry: the one table, every state ever created, and the states that no thread uses now.
// It is never destroyed (threads may end after static destruction); shutdown() empties it.
struct Registry {
  std::mutex mu;
  std::atomic<unsigned long> gen{1};  // changes at every shutdown; invalidates the per-thread caches
  Table* table = nullptr;
  std::vector<State*> all;
  std::vector<State*> idle;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache. Its destructor runs when the thread ends (whatever API created it) and hands the state
// back for reuse by later threads.
struct Slot {
  State* state = nullptr;
  const Table* table = nullptr;
  unsigned long gen = 0;
  ~Slot() {
    if (state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lk(r.mu);
    if (gen == r.gen.load(std::memory_order_relaxed)) r.idle.push_back(state);
  }
};

inline Slot& slot() {
  thread_local Slot s;
  return s;
}

inline void attach(Slot& s) {
  Registry& r = registry();
  std::lock_guard<std::mutex> lk(r.mu);
  if (r.table == nullptr) r.table = new Table;
  if (!r.idle.empty()) {
    s.state = r.idle.back();
    r.idle.pop_back();
  } else {
    s.state = new State;
    r.all.push_back(s.state);
  }
  s.table = r.table;
  s.gen = r.gen.load(std::memory_order_relaxed);
}

}  // namespace detail

// Interface without arguments: the library provides the table and a per-thread state.
inline long compute(long x) {
  detail::Slot& s = detail::slot();
  if (s.state == nullptr || s.gen != detail::registry().gen.load(std::memory_order_acquire)) detail::attach(s);
  return compute(*s.state, *s.table, x);
}

// Releases what the library holds. Programs call it once, at their end, when no other thread uses the library.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lk(r.mu);
  for (State* st : r.all) delete st;
  r.all.clear();
  r.idle.clear();
  delete r.table;
  r.table = nullptr;
  r.gen.fetch_add(1, std::memory_order_release);
}

}  // namespace numkit

#endif
