// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// Thread safety: evaluate() may be called from any thread and from several threads at once;
// shutdown() is called once, at the end of main, when no other thread is computing (the documented
// contract of the computing layer).
//
// xlib is kept to its documented usage, which is what makes it safe to share between threads:
//  - the global table is built by exactly one thread (fill_tables() is not idempotent) and released
//    by shutdown(); at most one table exists at any time;
//  - each thread uses the explicit-state interface (temp_alloc/temp_free/compute(x, s)) with a state
//    of its own, never shared with another thread at the same time. The convenience interface
//    (thread_init/thread_fini/compute(x)) is not used: thread_init() is not idempotent, and
//    compute(x) needs a state in the calling thread, which other front ends cannot guarantee for
//    the threads they run.
//
// A thread's state is released when the thread ends. States of threads that do not end - the
// workers of a pool that outlives main, e.g. OpenMP workers - are released by shutdown(), which is
// allowed: temp_free() may run in any thread, and no thread is computing then.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// Guarded by mu. present means: the table exists (xlib holds it). live lists every state the
// engine has built and not yet released.
inline std::mutex mu;
inline std::atomic<bool> present{false};
inline std::vector<xlib::State*> live;

// Makes the table exist, building it on the first call.
inline void ensure_table() {
  if (present.load(std::memory_order_acquire)) return;
  const std::lock_guard<std::mutex> lock(mu);
  if (!present.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    present.store(true, std::memory_order_release);
  }
}

// Releases a state if it is still alive (registered in live). The registry is the single source of
// truth for liveness, so a state is released exactly once, whether the thread ends before
// shutdown, after it, or not at all.
inline void release(xlib::State* state) {
  if (state == nullptr) return;
  const std::lock_guard<std::mutex> lock(mu);
  const auto it = std::find(live.begin(), live.end(), state);
  if (it != live.end()) {
    live.erase(it);
    xlib::temp_free(state);
  }
}

// Per-thread state of xlib. Each thread allocates it on its first evaluate() and releases it when
// the thread ends (or on shutdown() for threads that outlive main). Only the owning thread reads
// and uses its own storage, and each state is used by that thread alone, as xlib requires.
struct per_thread {
  xlib::State* state = nullptr;
  ~per_thread() {
    xlib::State* s = state;
    state = nullptr;
    release(s);
  }
};
inline thread_local per_thread tls;

}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  detail::ensure_table();
  xlib::State* s = detail::tls.state;
  if (s == nullptr) {
    s = xlib::temp_alloc();
    const std::lock_guard<std::mutex> lock(detail::mu);
    detail::live.push_back(s);
    detail::tls.state = s;
  }
  return xlib::compute(x, s);
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main,
// when no other thread is computing.
inline void shutdown() {
  detail::tls.state = nullptr;  // its state, if any, is in live and released below with the rest
  std::vector<xlib::State*> to_free;
  bool has_table = false;
  {
    const std::lock_guard<std::mutex> lock(detail::mu);
    to_free.swap(detail::live);
    has_table = detail::present.load(std::memory_order_relaxed);
    detail::present.store(false, std::memory_order_release);
  }
  for (xlib::State* s : to_free) xlib::temp_free(s);
  if (has_table) xlib::free_tables();
}

}  // namespace engine

#endif
