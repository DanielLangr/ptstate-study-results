// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate(), from one or several threads, and shutdown() once, at the end of
// main, when no other thread is computing; see README.md.
//
// How the layer respects the rules of xlib:
//   - the global table is built exactly once, by the single thread that wins the race to the
//     first evaluate(), and is released by shutdown();
//   - every computing thread uses a state that it alone uses, built with the explicit interface
//     (temp_alloc(), compute(x, state)) and kept in that thread's storage; a state is never
//     used by two threads at the same time;
//   - the registry below records every state that is alive, so that shutdown() can release the
//     states of the other threads, including the ones of threads that have already ended; each
//     state is released exactly once, either by the thread that ends or by shutdown().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The global table is built and not released yet.
inline std::atomic<bool> table_ready{false};
// Serializes the one-time build of the table, the registry of the states, and shutdown().
inline std::mutex mu;
// The states that are alive; each one is used by exactly one thread at a time.
inline std::set<xlib::State*> live_states;
// Bumped by shutdown(): tells a thread that the state it kept was released by a shutdown.
inline std::atomic<unsigned> epoch{0};

// The state of the calling thread. When the thread ends, the destructor releases the state if
// it is still alive; if shutdown() released it already, the destructor does nothing.
struct thread_data {
  xlib::State* state = nullptr;
  unsigned epoch_at_alloc = 0;
  ~thread_data() {
    if (state == nullptr) return;
    xlib::State* s = state;
    state = nullptr;
    bool still_mine = false;
    {
      std::lock_guard<std::mutex> lk(mu);
      still_mine = live_states.erase(s) != 0u;
    }
    if (still_mine) xlib::temp_free(s);
  }
};
inline thread_local thread_data this_thread;

// Builds the global table on the first call; one thread builds it, the others wait for it.
inline void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lk(mu);
  if (!table_ready.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_ready.store(true, std::memory_order_release);
  }
}

// The state of the calling thread; builds one if the thread has none, or if the state it kept
// was released by a shutdown().
inline xlib::State* ensure_state() {
  if (this_thread.state != nullptr &&
      this_thread.epoch_at_alloc == epoch.load(std::memory_order_acquire)) {
    return this_thread.state;
  }
  std::lock_guard<std::mutex> lk(mu);
  this_thread.state = xlib::temp_alloc();
  this_thread.epoch_at_alloc = epoch.load(std::memory_order_relaxed);
  live_states.insert(this_thread.state);
  return this_thread.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Thread-safe: it may be called from several threads at once.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::ensure_state());
}

// Releases the global table and all the states, including the ones of threads other than the
// calling one. A front end calls it once, at the end of main, when no other thread is computing.
inline void shutdown() {
  {
    std::lock_guard<std::mutex> lk(detail::mu);
    for (xlib::State* s : detail::live_states) xlib::temp_free(s);
    detail::live_states.clear();
  }
  detail::table_ready.store(false, std::memory_order_release);
  xlib::free_tables();
  detail::epoch.fetch_add(1, std::memory_order_release);
}

}  // namespace engine

#endif
