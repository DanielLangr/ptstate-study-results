// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {
inline std::atomic<Table*> table{nullptr};

// Owner of all live states. A thread's state is created on first use (or by thread_init) and is released
// when the thread ends, when thread_fini ends its last use, or by global_fini, whichever comes first.
// global_fini releases the states of threads that are still running (thread pools, OpenMP workers) and
// bumps the generation, which makes the pointers cached in those threads stale. The registry is leaked on
// purpose so that it outlives the thread-exit hooks of threads that end late.
struct Registry {
  std::mutex mu;
  std::unordered_set<State*> live;
  std::atomic<unsigned long> generation{1};
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache. Its destructor runs at the end of any thread created with the C++ or POSIX API.
struct Local {
  State* state = nullptr;
  unsigned long generation = 0;
  int depth = 0;  // thread_init calls not yet matched by thread_fini

  State* valid() const {
    return state != nullptr && generation == registry().generation.load(std::memory_order_acquire) ? state
                                                                                                    : nullptr;
  }

  void release() {
    State* s = valid();
    state = nullptr;
    depth = 0;
    if (s == nullptr) return;
    Registry& r = registry();
    {
      std::lock_guard<std::mutex> lock(r.mu);
      // Not found: global_fini released it already.
      if (r.live.erase(s) == 0) return;
    }
    delete s;
  }

  ~Local() { release(); }
};

inline thread_local Local local;

inline State* acquire() {
  Local& l = local;
  if (State* s = l.valid()) return s;
  Registry& r = registry();
  State* s = new State;
  {
    std::lock_guard<std::mutex> lock(r.mu);
    r.live.insert(s);
    l.generation = r.generation.load(std::memory_order_relaxed);
  }
  l.state = s;
  l.depth = 0;
  return s;
}
}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() {
  if (detail::table.load() != nullptr) return;
  Table* t = new Table;
  Table* expected = nullptr;
  if (!detail::table.compare_exchange_strong(expected, t)) delete t;
}

// Releases the global table and all states. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::unordered_set<State*> victims;
  {
    std::lock_guard<std::mutex> lock(r.mu);
    victims.swap(r.live);
    r.generation.fetch_add(1, std::memory_order_release);
  }
  for (State* s : victims) delete s;
}

// Builds the scratch state of the calling thread, if it has none. Optional: compute() builds it on demand.
// Calls nest: the state is released by the thread_fini that matches the first thread_init.
inline void thread_init() {
  detail::acquire();
  ++detail::local.depth;
}

// Releases the scratch state of the calling thread when the matching thread_init ends. Optional: a state
// is also released when its thread ends and by global_fini.
inline void thread_fini() {
  detail::Local& l = detail::local;
  if (l.depth > 1) {
    --l.depth;
    return;
  }
  l.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  const Table* t = detail::table.load();
  return detail::compute_with(t != nullptr ? detail::acquire() : nullptr, t, x);
}

}  // namespace tabkit

#endif
