// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// The rules of xlib that this layer upholds:
//   - the table: xlib::fill_tables() builds the table without checking whether one exists already,
//     and at most one table may exist at any time, so it is called exactly once, under a once flag;
//     the table itself is released exactly once, at the end of the process;
//   - the scratch states: each thread builds its own state (with the explicit-state interface, because
//     the convenience interface's thread_init() is not idempotent), reuses it from call to call, and
//     releases it in host_thread_end() or, if the thread ends while still holding it, at thread exit;
//   - a state is never shared: every thread builds and uses only its own.
//
// The table is not released in host_main_end(): the layer may still be used after that call, and the
// table must exist during every computation.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// Builds the table if it does not exist. The fast path is a plain load of xlib's own (atomic) table
// pointer, so a thread that only sees an existing table takes no lock and no flag.
inline std::once_flag table_once;

inline void ensure_table() {
  if (xlib::detail::table.load(std::memory_order_acquire) != nullptr) return;
  std::call_once(table_once, xlib::fill_tables);
}

// Registers the one-time release of the table at the end of the process. (free_tables() is
// idempotent, so the call is safe even if the table no longer exists.)
struct TableGuard {
  ~TableGuard() { xlib::free_tables(); }
};

inline TableGuard& table_guard() {
  static TableGuard guard;
  return guard;
}

// The scratch state of the calling thread.
inline thread_local xlib::State* scratch = nullptr;

// Releases the state at thread exit if the thread ends while still holding it.
struct ScratchGuard {
  ~ScratchGuard() {
    if (scratch != nullptr) {
      xlib::temp_free(scratch);
      scratch = nullptr;
    }
  }
};

inline ScratchGuard& guard() {
  static thread_local ScratchGuard g;
  return g;
}

// Builds the state of the calling thread if it does not exist yet; called threads reuse it.
inline void ensure_scratch() {
  guard();  // register the exit-time release before building the state
  if (scratch == nullptr) scratch = xlib::temp_alloc();
}

inline void release_scratch() {
  if (scratch != nullptr) {
    xlib::temp_free(scratch);
    scratch = nullptr;
  }
}

}  // namespace detail

// By a thread before it starts to use the computing layer (README.md, "Calls made by front ends").
// Idempotent: a thread that began and has not yet ended keeps its state.
inline void host_thread_begin() {
  detail::ensure_table();
  detail::table_guard();
  detail::ensure_scratch();
}

// By the same thread when that use ends. Idempotent.
inline void host_thread_end() { detail::release_scratch(); }

// By the main thread once at the end of main, when every other thread that used the layer has been
// joined or is an idle worker of a runtime. Under that contract no state is outstanding that this
// thread could release, so this only registers the release of the table at the end of the process.
inline void host_main_end() {
  detail::release_scratch();
  detail::ensure_table();
  detail::table_guard();
}

// 2 * x + 1, computed with xlib. The calling thread is expected to have called host_thread_begin()
// (or to hold a state from an earlier call); the ensures keep the guarantees if a use starts without
// one.
inline long evaluate(long x) {
  detail::ensure_table();
  detail::table_guard();
  detail::ensure_scratch();
  return xlib::compute(x, detail::scratch);
}

}  // namespace engine

#endif
