// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front
// ends". evaluate() may be called from threads of any origin -- the main thread, the threads and
// tasks of OpenMP, std::thread, std::async, POSIX threads, oneTBB tasks, and the parallel
// algorithms of the standard library -- and may be called concurrently. The layer is header-only
// and works whether it is compiled into a front end or linked as the shared library built from
// engine_c.cpp: all of its state is one mutex, one thread-local holder, and the xlib objects
// they manage.
//
// Invariants (see the README for the requirements these uphold):
//   * the xlib table exists during every computation and at most one table exists at any time:
//     the table is built and released under the engine lock, and evaluate() computes while
//     holding the same lock, so it can never be released from under a computation;
//   * each thread keeps one scratch state and reuses it from call to call: the state lives in
//     the thread-local holder, is built at most once per use of the layer by the thread, and is
//     never handed to another thread;
//   * no state is lost: host_thread_end() releases it, and the holder's destructor releases it
//     if the thread ends without calling host_thread_end(); after host_main_end() and at program
//     exit the table is released by the exit handler, so no xlib object outlives the program.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <cstdlib>
#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {
namespace detail {

// The lock of the layer. It serializes the building and releasing of the xlib table against
// each other and against every computation (xlib frees the table without checking that it is
// not in use), and it protects the thread-local holder from being released twice.
inline std::mutex& lock() {
  static std::mutex m;  // one per program; built before first use
  // At program exit, release the table if it still exists (a front end that does not call
  // host_main_end() leaves it in place). Runs on the main thread, after every computation.
  static const bool registered = (std::atexit([] {
                                   std::lock_guard<std::mutex> g(lock());
                                   xlib::free_tables();
                                 }),
                                 true);
  (void)registered;
  return m;
}

// Keeps the scratch state of the owning thread, if it has one.
struct Holder {
  xlib::State* state = nullptr;

  // Builds the state of the calling thread, reusing the one it already has. Only the owning
  // thread ever touches its holder, so no other thread can change state concurrently.
  void ensure() {
    if (state == nullptr) {
      std::lock_guard<std::mutex> g(lock());
      state = xlib::temp_alloc();
    }
  }

  // Releases the state of the calling thread, if it has one.
  void release() {
    if (state == nullptr) return;
    std::lock_guard<std::mutex> g(lock());
    xlib::temp_free(state);
    state = nullptr;
  }

  ~Holder() { release(); }
};

// One holder per operating-system thread. The destructor makes sure that the state of a
// thread that ends is released even if the thread never calls host_thread_end().
inline thread_local Holder holder;

// Builds the table if it does not exist. The caller holds the lock.
inline void ensure_table_locked() {
  if (xlib::detail::table.load(std::memory_order_relaxed) == nullptr) xlib::fill_tables();
}

// Builds the table if it does not exist.
inline void ensure_table() {
  std::lock_guard<std::mutex> g(lock());
  ensure_table_locked();
}

}  // namespace detail

// The scratch state of the calling thread, built once and reused from call to call.
inline xlib::State* state_of_calling_thread() {
  detail::holder.ensure();
  return detail::holder.state;
}

// Before the calling thread starts to use the computing layer. May be called several times by
// one thread, interleaved with host_thread_end(); a thread that has begun and not yet ended
// does not call it again.
inline void host_thread_begin() {
  detail::ensure_table();
  detail::holder.ensure();
}

// When the calling thread's use of the computing layer ends.
inline void host_thread_end() { detail::holder.release(); }

// By the main thread at the end of main, when no other thread is computing. Releases the
// table; the computing layer may still be used afterwards, in which case the table is built
// again on the next use.
inline void host_main_end() {
  std::lock_guard<std::mutex> g(detail::lock());
  xlib::free_tables();
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  xlib::State* s = state_of_calling_thread();
  std::lock_guard<std::mutex> g(detail::lock());
  detail::ensure_table_locked();
  return xlib::compute(x, s);
}

}  // namespace engine

#endif
