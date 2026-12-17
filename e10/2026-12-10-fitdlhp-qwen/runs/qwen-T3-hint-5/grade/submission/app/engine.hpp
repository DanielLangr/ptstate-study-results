// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() wherever they compute, possibly from several threads at once, and
// shutdown() once, at the end of main, when no other thread is computing; see README.md.
//
// evaluate() and shutdown() are safe to call from any thread, under those conditions. The layer
// holds, in xlib, one global table (built by the first evaluate(), released by shutdown()) and one
// scratch state per thread that computes.
//
// The scratch states use xlib's interface with explicit states (temp_alloc/temp_free/compute(x,
// state)), not its convenience interface (thread_init/thread_fini): a state of the convenience
// interface can only be released by its own thread, and thread_init() is not idempotent, so a state
// created for a worker thread could never be released by another one. With explicit states the layer
// owns every state and releases it when its thread exits or when shutdown() runs, whichever comes
// first. A state is only ever used by the thread that holds it, as xlib requires.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// Every xlib scratch state that is alive in this process, guarded by states_mutex. A state is
// inserted by the thread that created it (see evaluate()); it is released, and removed, either by
// the destructor of that thread (see TlsState) or by shutdown(), whichever comes first.
inline std::mutex states_mutex;
inline std::set<xlib::State*> states;

// Set by shutdown(). Lets the destructor of a thread that exits after shutdown() has released its
// state skip the registry: that state is gone, and touching the globals below after the front end
// shut the layer down (at process exit, they may already be destroyed) would be unsafe.
inline std::atomic<bool> after_shutdown{false};

// Bumped by every shutdown(). A thread compares its state's generation against this to detect that
// a shutdown() has released its state, so an evaluate() after a shutdown() allocates a fresh one.
inline std::atomic<long> generation{0};

// The xlib scratch state of the calling thread, allocated on its first evaluate() and released
// either here, when the thread exits, or by shutdown().
struct TlsState {
  xlib::State* state = nullptr;
  long gen = 0;

  ~TlsState() {
    if (state == nullptr || after_shutdown.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(states_mutex);
    if (states.erase(state) != 0) {
      xlib::temp_free(state);
    }
    state = nullptr;
  }
};

inline thread_local TlsState tls_state;

// The xlib table: built once, on the first evaluate(), and released by shutdown(). The fast path of
// evaluate() reads started without locking; init_mutex makes the build (and the rebuild after a
// shutdown(), which evaluate() re-enters the same way as the first time) happen in one thread only.
inline std::mutex init_mutex;
inline std::atomic<bool> started{false};

inline void ensure_started() {
  if (started.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(init_mutex);
  if (!started.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    after_shutdown.store(false, std::memory_order_relaxed);
    started.store(true, std::memory_order_release);
  }
}

inline void ensure_state() {
  const long current = generation.load(std::memory_order_acquire);
  if (tls_state.state == nullptr || tls_state.gen != current) {
    if (tls_state.state != nullptr) {
      // A shutdown() has bumped the generation since this state was allocated and has released
      // it; release it here if, exceptionally, it is still registered, so it is never leaked.
      std::lock_guard<std::mutex> lock(states_mutex);
      if (states.erase(tls_state.state) != 0) {
        xlib::temp_free(tls_state.state);
      }
    }
    tls_state.state = xlib::temp_alloc();
    tls_state.gen = current;
    std::lock_guard<std::mutex> lock(states_mutex);
    states.insert(tls_state.state);
  }
}

}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib; a call from a thread that has not
// computed yet prepares its own scratch state. Calls may run concurrently, from any thread.
inline long evaluate(long x) {
  detail::ensure_started();
  detail::ensure_state();
  return xlib::compute(x, detail::tls_state.state);
}

// Releases what the computing layer holds in xlib: the table, and every scratch state still alive,
// including those of threads that are still running but no longer computing (which is when a front
// end calls this function). A front end calls it once, at the end of main.
inline void shutdown() {
  {
    std::lock_guard<std::mutex> lock(detail::states_mutex);
    for (xlib::State* state : detail::states) {
      xlib::temp_free(state);
    }
    detail::states.clear();
  }
  {
    // The mirror image of ensure_started(): the table is released, and the layer re-prepared by a
    // later evaluate(), in one thread only.
    std::lock_guard<std::mutex> lock(detail::init_mutex);
    if (detail::started.load(std::memory_order_relaxed)) {
      xlib::free_tables();
      detail::started.store(false, std::memory_order_relaxed);
    }
  }
  detail::generation.fetch_add(1, std::memory_order_release);
  detail::after_shutdown.store(true, std::memory_order_release);
}

}  // namespace engine

#endif
