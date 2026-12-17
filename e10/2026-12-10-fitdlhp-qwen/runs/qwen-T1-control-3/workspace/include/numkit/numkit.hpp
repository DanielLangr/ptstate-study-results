// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// What the library holds for the argument-less compute: one table for all threads, and one scratch state
// per calling thread (a state must not be used by two threads at the same time). Both are built lazily on
// first use and released by shutdown(). One mutex guards them; a thread holds it while it uses its state,
// so shutdown() can never release an object in the middle of a computation.

// The storage is deliberately leaked: the per-thread destructor below may still run after shutdown(),
// even at thread or process exit, when other statics of the program may already be gone; it must always
// find live objects.
inline std::mutex& lib_mutex() { static std::mutex* const p = new std::mutex; return *p; }
inline std::unique_ptr<Table>& table_slot() {
  static std::unique_ptr<Table>* const p = new std::unique_ptr<Table>;
  return *p;
}
inline std::map<std::thread::id, std::unique_ptr<State>>& state_map() {
  static std::map<std::thread::id, std::unique_ptr<State>>* const p =
      new std::map<std::thread::id, std::unique_ptr<State>>;
  return *p;
}

// Bumped by shutdown(): a thread's cached state is trusted only while its epoch matches this one, so a
// state released by shutdown() is never used (or even looked at) again.
inline long long& lib_epoch() { static long long* const p = new long long(0); return *p; }

// Per-thread cache of the thread's state, valid only while `epoch` equals lib_epoch().
struct thread_cache {
  State* state = nullptr;
  long long epoch = 0;
  // The thread exits: release its state. Only this thread can be inside its state, and shutdown()
  // releases the map under the same lock, so this cannot race.
  ~thread_cache() {
    std::lock_guard<std::mutex> lk(lib_mutex());
    state_map().erase(std::this_thread::get_id());
    state = nullptr;
  }
};
inline thread_cache& thread_cache_of() { static thread_local thread_cache c; return c; }

}  // namespace detail

// Interface without explicit state: the library provides the global table and a scratch state of the
// calling thread (one per thread, reused across calls). It returns the same value as
// compute(state, table, x).
inline long compute(long x) {
  detail::thread_cache& c = detail::thread_cache_of();
  std::lock_guard<std::mutex> lk(detail::lib_mutex());
  if (c.state == nullptr || c.epoch != detail::lib_epoch()) {
    // First use on this thread, or use after shutdown(): build a fresh table and state.
    auto& slot = detail::state_map()[std::this_thread::get_id()];
    if (!slot) slot = std::make_unique<State>();
    c.state = slot.get();
    c.epoch = detail::lib_epoch();
    if (!detail::table_slot()) detail::table_slot() = std::make_unique<Table>();
  }
  return detail::compute_with(c.state, &*detail::table_slot(), x);
}

// Releases what the library holds: the table and the scratch state of every thread that used the
// argument-less compute (the state of a thread that has already exited is released by its thread_cache
// destructor). Programs call it once, at their end, when no other thread is using the library (see
// README.md); a program that loaded the shared library with dlopen calls it before dlclose.
inline void shutdown() {
  std::lock_guard<std::mutex> lk(detail::lib_mutex());
  detail::table_slot().reset();
  detail::state_map().clear();
  ++detail::lib_epoch();
}

}  // namespace numkit

#endif
