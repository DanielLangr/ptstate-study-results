// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// Thread use:
//   - evaluate() may be called from any threads, concurrently; the threads may be created by any
//     threading API.
//   - shutdown() is called once, at the end of main, when no other thread is computing.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The xlib table: built by exactly one thread before the first computation, released by
// shutdown(). `ready` records its existence; `guard` is held only while it is being built.
inline std::atomic<bool> table_ready{false};
inline std::mutex guard;

// The scratch states of xlib. Each thread that computes keeps one state of its own (building one
// is expensive, so it is built once and reused on every call), in the thread_local slot below.
// The state is also registered in `states`, so that it is released when its thread is gone: by the
// destructor of the slot when the thread ends, or, for threading runtimes that never run
// destructors of thread storage, by shutdown(). A state is used by its thread only, so this
// respects the rule that a state must not be used by two threads at the same time.
inline std::vector<xlib::State*> states;

inline void free_states_locked() {
  for (xlib::State* state : states) xlib::temp_free(state);
  states.clear();
}

struct local_state {
  xlib::State* state = nullptr;
  // Runs when the thread ends, before the thread is gone; releases the state if it has not been
  // released already (for instance by shutdown()).
  ~local_state() {
    if (state == nullptr) return;
    std::lock_guard lock(guard);
    if (std::find(states.begin(), states.end(), state) != states.end()) {
      states.erase(std::remove(states.begin(), states.end(), state), states.end());
      xlib::temp_free(state);
    }
  }
};
inline thread_local local_state local;

// The scratch state of the calling thread, built on its first use.
inline xlib::State* thread_state() {
  if (local.state == nullptr) {
    std::lock_guard lock(guard);
    local.state = xlib::temp_alloc();
    states.push_back(local.state);
  }
  return local.state;
}

// The xlib table, built on first use.
inline void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard lock(guard);
  if (!table_ready.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_ready.store(true, std::memory_order_release);
  }
}

}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. May be called from several
// threads at the same time.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::thread_state());
}

// Releases what the computing layer holds in xlib: the scratch states that are still registered
// (those of threads that have ended, and this thread's own) and the table. A front end calls it
// once, at the end of main, when no other thread is computing.
inline void shutdown() {
  {
    detail::local.state = nullptr;
    std::lock_guard lock(detail::guard);
    detail::free_states_locked();
  }
  if (detail::table_ready.exchange(false, std::memory_order_acq_rel)) {
    xlib::free_tables();
  }
}

}  // namespace engine

#endif
