// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() from any thread and, at the end of main, shutdown(); see README.md. No
// per-thread calls are needed: the engine keeps the scratch state of xlib, created at first use in a
// thread and kept in a registry, and it releases everything in shutdown().
//
// Header-only: the management below is marked inline, so each linked copy of the header (an executable,
// or libengine.so, built from engine_c.cpp) keeps one registry of its own, and each copy is finalized
// by its own call of shutdown().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// why: std::atomic of trivial types has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};        // incremented by shutdown()
inline std::atomic<bool> table_filled{false};  // the table of xlib exists

// why a registry: every state stays reachable from the engine, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the process have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table of xlib
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the engine is used from a static destructor after main (L2).
struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access (L9)

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by shutdown(), and its
    // address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The table of xlib, created at first use under the lock, not in a construct that assumes a team of
// threads (L6). xlib's fill_tables() is not idempotent, so it is called at most once per table.
inline void ensure_table() {
  if (table_filled.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_filled.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_filled.store(true, std::memory_order_release);
  }
}

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
inline xlib::State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after shutdown()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<xlib::State> s(xlib::temp_alloc());
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!table_filled.load(std::memory_order_relaxed)) {
      xlib::fill_tables();
      table_filled.store(true, std::memory_order_release);
    }
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// ---- L1: interface with explicit state ----------------------------------------------------------------
// Works with threads of any origin. The caller decides where the states live and when they are released;
// they are released by state_release(), not by shutdown().
inline xlib::State* state_create() {  // callable from any thread
  detail::ensure_table();
  return xlib::temp_alloc();
}
inline void state_release(xlib::State* s) {  // callable from any thread, not only from the creating one
  xlib::temp_free(s);
}
// 2 * x + 1, computed with the given state; a state must not be used by two threads at the same time.
inline long compute(xlib::State* s, long x) {
  detail::ensure_table();
  return xlib::compute(x, s);
}

// ---- L2: the same function with hidden state ----------------------------------------------------------
// 2 * x + 1, computed with xlib, from the state of the calling thread, which the engine creates at first
// use and releases with shutdown(). Callable from any thread; no per-thread calls are needed.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// ---- L3: optional process-level finalization ----------------------------------------------------------
// Releases the states of ALL threads and the table of xlib.
// Precondition: no other thread is inside the engine, now or until shutdown() returns. The engine cannot
//   check this. Typically called at the end of main, after all threads that use the engine have been
//   joined or are idle workers of a pool.
// Without the call nothing is lost: the states stay reachable from the engine until the process ends, and
// the states of threads that are still running when the process exits are intentionally left.
// The engine can be used again after the call: a later use recreates the table and the states.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the engine usable again. It does NOT make
  // shutdown() safe while another thread is inside the engine (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (detail::table_filled.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
}

}  // namespace engine

#endif  // APP_ENGINE_HPP
