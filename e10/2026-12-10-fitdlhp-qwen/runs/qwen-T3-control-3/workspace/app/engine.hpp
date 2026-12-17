// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() wherever they compute -- from any number of threads at once -- and
// shutdown() once, at the end of main, when no thread is computing; see README.md.
//
// Rules of xlib that the layer upholds:
//   - the table is filled by one thread exactly once and must exist during every computation;
//     at most one table may exist at any time. evaluate() fills it on first use; shutdown()
//     releases it (a later evaluate() fills a new one, as the single-threaded layer did).
//   - each computation needs a scratch state that no other thread uses at the same time, and a
//     state is expensive to build. Each thread that computes gets its own state on its first
//     call to evaluate(); the state is released as soon as it is no longer needed: when the
//     thread ends, or when shutdown() runs, whichever comes first.
//
// Every state is released exactly once, and never used after release: a state is put into the
// global list exactly once (when it is built), and it is released by exactly one of shutdown(),
// which releases every state that is in the list, and the destructor of the handle of the
// thread that built it, which releases it only while it is still in the list. A state is
// released only from the thread that built it or from the thread that calls shutdown() (then
// no other thread is computing, by the contract with front ends), so a state is never used
// and never released from two threads at once.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// Global state of the layer, held for the whole lifetime of the process and intentionally never
// destroyed: the destructors of the per-thread handles below may run while the process is
// ending, after main, and they must still be able to take the mutex. (One mutex and one small
// vector are left behind at process exit; they hold nothing of the program's.)
struct Global {
  std::mutex mutex;  // guards `states` and the one-time preparation below
  std::vector<xlib::State*> states;  // states that exist and are not yet released
};

inline Global& global() {
  static Global* g = new Global;
  return *g;
}

// True while the table exists; set and cleared only while holding global().mutex. The variable
// is trivially destroyed, so it stays usable from destructors at process exit.
inline std::atomic<bool> table_ready{false};

// The state of the calling thread, if this thread has one. It is non-null until the state is
// released -- from this thread at thread exit, or from the thread that calls shutdown() -- and
// then evaluate() builds a new one if this thread computes again.
struct Handle {
  xlib::State* state = nullptr;

  ~Handle() {
    if (state == nullptr) return;
    Global& g = global();
    // Release under the mutex: once the lock is given up, the state is already destroyed, so the
    // diagnostics counters are stable as soon as shutdown() returns. If the state is not in the
    // list, shutdown() has released it already, so there is nothing to do.
    std::lock_guard<std::mutex> lk(g.mutex);
    for (auto it = g.states.begin(); it != g.states.end(); ++it) {
      if (*it == state) {
        g.states.erase(it);
        xlib::temp_free(state);
        break;
      }
    }
  }
};

inline thread_local Handle tls_handle;

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called from any thread, from several threads at once.
// The first call prepares xlib: it fills the table and builds the state of the calling thread.
inline long evaluate(long x) {
  if (!detail::table_ready.load(std::memory_order_acquire)) {
    detail::Global& g = detail::global();
    std::lock_guard<std::mutex> lk(g.mutex);
    if (!detail::table_ready.load(std::memory_order_relaxed)) {
      xlib::fill_tables();  // called by one thread; the table does not exist yet
      detail::table_ready.store(true, std::memory_order_relaxed);
    }
  }
  detail::Handle& handle = detail::tls_handle;
  if (handle.state == nullptr) {
    handle.state = xlib::temp_alloc();
    detail::Global& g = detail::global();
    std::lock_guard<std::mutex> lk(g.mutex);
    g.states.push_back(handle.state);
  }
  return xlib::compute(x, handle.state);
}

// Releases what the computing layer holds in xlib: the states of all threads that computed and
// the table. A front end calls it once, at the end of main, when no other thread is computing.
inline void shutdown() {
  detail::Global& g = detail::global();
  {
    std::lock_guard<std::mutex> lk(g.mutex);
    for (xlib::State* s : g.states) xlib::temp_free(s);
    g.states.clear();
  }
  if (detail::table_ready.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
  detail::tls_handle.state = nullptr;  // the calling thread's state was released above
}

}  // namespace engine

#endif
