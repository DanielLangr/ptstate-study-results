// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The scratch state of a thread is created on first use by compute(), so programs need no per-thread calls.
// thread_init() and thread_fini() remain for existing programs; they nest (a counter per thread), so a
// thread that is initialized already can call them again without leaking a state. States still alive are
// released when their thread ends or, at the latest, by global_fini().
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace tabkit {

namespace detail {

inline std::atomic<Table*> table{nullptr};

// Incremented by global_fini(); a thread-local record of an older epoch refers to freed states.
inline std::atomic<unsigned long> epoch{0};

// All live states. Never destroyed, so that threads ending after static destruction can still use it.
struct Registry {
  std::mutex mutex;
  std::vector<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline void release(State* s) {
  Registry& r = registry();
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    auto it = std::find(r.states.begin(), r.states.end(), s);
    if (it == r.states.end()) return;  // already released by global_fini()
    *it = r.states.back();
    r.states.pop_back();
  }
  delete s;
}

struct Local {
  State* state = nullptr;
  unsigned long ep = 0;
  long depth = 0;  // thread_init() calls not yet matched by thread_fini()

  // Forget a state that global_fini() has freed.
  void sync() {
    unsigned long e = epoch.load();
    if (ep != e) {
      state = nullptr;
      depth = 0;
      ep = e;
    }
  }
  void drop() {
    if (state) release(state);
    state = nullptr;
  }
  State* get() {
    sync();
    if (!state) {
      Registry& r = registry();
      State* s = new State;
      std::lock_guard<std::mutex> lock(r.mutex);
      r.states.push_back(s);
      state = s;
    }
    return state;
  }
  ~Local() {
    sync();
    drop();
  }
};

inline thread_local Local local;

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::table = new Table; }

// Releases the global table and all scratch states still alive. Call once, at the end of main.
inline void global_fini() {
  delete detail::table.exchange(nullptr);
  detail::Registry& r = detail::registry();
  std::vector<State*> states;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    states.swap(r.states);
    detail::epoch.fetch_add(1);
  }
  for (State* s : states) delete s;
}

// Optional: prepares the scratch state of the calling thread. Calls nest.
inline void thread_init() {
  detail::local.sync();
  ++detail::local.depth;
  detail::local.get();
}

// Optional: releases the scratch state of the calling thread when the matching outermost thread_init() ends.
inline void thread_fini() {
  detail::Local& l = detail::local;
  l.sync();
  if (l.depth > 0) --l.depth;
  if (l.depth == 0) l.drop();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::table.load() ? detail::local.get() : nullptr;
  return detail::compute_with(s, detail::table, x);
}

}  // namespace tabkit

#endif
