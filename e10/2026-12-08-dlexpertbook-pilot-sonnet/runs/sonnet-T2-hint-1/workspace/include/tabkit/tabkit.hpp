// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Threading model: every thread gets its scratch state lazily on its first compute(), so no per-thread
// call is needed. All live states are registered, so that global_fini() (and, as a last resort, the
// destruction of the library itself) can destroy the states of threads that are still alive, such as idle
// workers of a runtime. A state of a thread that ends is destroyed by a thread_local destructor, unless
// it was destroyed by global_fini() before. An epoch, incremented whenever the registered states are
// destroyed, tells a thread whether its cached state pointer is still valid.
//
// thread_init()/thread_fini() are kept for existing programs. They nest: the state of a thread is
// released by the thread_fini() that balances the first thread_init(), so a thread that is initialized
// already may call the pair again without losing its state.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Global data. Allocated once and never freed, so that it outlives every thread_local destructor and
// every static destructor, whatever their order.
struct Globals {
  std::mutex mutex;
  std::atomic<Table*> table{nullptr};
  std::atomic<unsigned long> epoch{1};
  std::unordered_set<State*> states;  // live states, guarded by mutex
};

inline Globals& globals() {
  static Globals* g = new Globals;
  return *g;
}

// Destroys the table and all registered states. The caller holds the mutex.
inline void destroy_all(Globals& g, bool states_too) {
  delete g.table.exchange(nullptr, std::memory_order_acq_rel);
  if (states_too) {
    for (State* s : g.states) delete s;
    g.states.clear();
    g.epoch.fetch_add(1, std::memory_order_acq_rel);
  }
}

// Per-thread data. Constant-initialized; its destructor runs when the thread ends.
struct Holder {
  State* state = nullptr;
  unsigned long epoch = 0;  // epoch in which state was registered
  long depth = 0;           // nesting of thread_init()
  bool dying = false;       // the destructor has run

  constexpr Holder() = default;
  Holder(const Holder&) = delete;
  Holder& operator=(const Holder&) = delete;

  // Destroys the state of this thread if it is still registered.
  void release() {
    if (state == nullptr) return;
    Globals& g = globals();
    {
      std::lock_guard<std::mutex> lock(g.mutex);
      if (epoch == g.epoch.load(std::memory_order_acquire) && g.states.erase(state) != 0) delete state;
    }
    state = nullptr;
  }

  ~Holder() {
    release();
    dying = true;
  }
};

inline thread_local Holder holder;

// The state of the calling thread, built if needed. Returns nullptr if the thread is ending.
inline State* acquire_state() {
  Holder& h = holder;
  Globals& g = globals();
  if (h.state != nullptr && h.epoch == g.epoch.load(std::memory_order_acquire)) return h.state;
  if (h.dying) return nullptr;
  State* s = new State;
  {
    std::lock_guard<std::mutex> lock(g.mutex);
    g.states.insert(s);
    h.epoch = g.epoch.load(std::memory_order_relaxed);
  }
  h.state = s;  // a stale pointer (destroyed by global_fini) is simply replaced
  return s;
}

// The global table, built if needed.
inline Table* acquire_table() {
  Globals& g = globals();
  Table* t = g.table.load(std::memory_order_acquire);
  if (t != nullptr) return t;
  std::lock_guard<std::mutex> lock(g.mutex);
  t = g.table.load(std::memory_order_relaxed);
  if (t == nullptr) {
    t = new Table;
    g.table.store(t, std::memory_order_release);
  }
  return t;
}

// Last resort: destroys what is left when the library itself is destroyed (end of the program, or dlclose).
struct Finalizer {
  ~Finalizer() {
    Globals& g = globals();
    std::lock_guard<std::mutex> lock(g.mutex);
    destroy_all(g, true);
  }
};
inline Finalizer finalizer;

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library.
inline void global_init() { detail::acquire_table(); }

// Releases the global table and all scratch states. Call once, at the end of main, when all other threads
// that used the library have been joined or are idle. The library may still be used afterwards.
inline void global_fini() {
  detail::Globals& g = detail::globals();
  std::lock_guard<std::mutex> lock(g.mutex);
  detail::destroy_all(g, true);
}

// Builds the scratch state of the calling thread. Optional: compute() builds it if needed.
inline void thread_init() {
  ++detail::holder.depth;
  detail::acquire_state();
}

// Releases the scratch state of the calling thread when this call balances the first thread_init().
inline void thread_fini() {
  detail::Holder& h = detail::holder;
  if (h.depth > 0) --h.depth;
  if (h.depth == 0) h.release();
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table.
inline long compute(long x) {
  State* s = detail::acquire_state();
  Table* t = detail::acquire_table();
  if (s == nullptr) {  // called from a thread_local destructor after ours: use a temporary state
    State tmp;
    return detail::compute_with(&tmp, t, x);
  }
  return detail::compute_with(s, t, x);
}

}  // namespace tabkit

#endif
