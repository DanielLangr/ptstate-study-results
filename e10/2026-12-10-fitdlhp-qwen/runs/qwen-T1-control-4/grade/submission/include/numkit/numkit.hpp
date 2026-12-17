// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <memory>
#include <mutex>

#include "state.hpp"

namespace numkit {
namespace detail {

// The one table of the library: the slot is the single point where it is created and released.
// At most one table may exist at any time, so exactly one slot exists, and it is built on first use.
inline std::unique_ptr<Table>& table_slot() {
  static std::unique_ptr<Table> slot;
  return slot;
}

// Serialization of the slot, touched only here and in shutdown().
inline std::mutex& table_lock() {
  static std::mutex lock;
  return lock;
}

// The one table of the library, built on first use.
inline Table& the_table() {
  std::lock_guard<std::mutex> lock(table_lock());
  auto& slot = table_slot();
  if (!slot) slot = std::make_unique<Table>();
  return *slot;
}

}  // namespace detail

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// The library provides the table and a scratch state: the table is the one global table of the library
// (built once, on first use, and released by shutdown()), and each thread that calls the library uses a
// state of its own, built on that thread's first call. The two rules of the explicit interface are thus
// upheld without the caller having to provide or manage anything.
// The table is taken from the slot, not from a cached reference: shutdown() may release it, so the
// reference to it must not outlive the release.
inline long compute(long x) {
  static thread_local State state;
  return detail::compute_with(&state, &detail::the_table(), x);
}

// Releases what the library holds: the global table. The per-thread states are released when their
// threads end, which shutdown() guarantees is done by the time it is called for the last time a program
// may hold the library: at the end of main, or, for a program that loaded the shared library, when it
// closes it, which releases the states of the threads that are still alive (see README.md).
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::table_lock());
  detail::table_slot().reset();
}

}  // namespace numkit

#endif
