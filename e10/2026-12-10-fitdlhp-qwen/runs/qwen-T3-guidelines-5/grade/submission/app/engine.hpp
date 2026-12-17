// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() is thread-safe: it may be called from threads of any origin (std::thread, OpenMP, a
// thread pool). Every thread computes with its own scratch state of xlib, which the layer creates
// at the first use in the thread and releases when the thread exits or in shutdown(); all threads
// share the global table of xlib, which is read-only during the computation.
//
// The scratch state is reusable data: its content does not affect the result of a computation.
// A state that stays in a thread that does not end before the process exits is therefore harmless,
// and nothing that must happen depends on a thread-exit hook.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The scratch states the layer owns, one per thread at a time.
// "new" and never deleted: a thread may end, and run the destructor of Owner, after the static
// objects of the process have been destroyed (L5); and every state stays reachable from here, so
// one thread can release the states of all the others, also of pool threads that never end (L2, L4).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table of xlib
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // never destroyed (L5)
  return *r;
}

// Bumped by shutdown(): tells a thread that the state its slot points to has been released (L3).
// std::atomic of a trivial type has no destructor, so it is valid for the whole life of the
// process, also during static destruction (L5).
inline std::atomic<long> generation{0};
// The table of xlib exists: created at the first use, released only by shutdown(). At most one
// table may exist at a time, and the table must exist during every computation of xlib.
inline std::atomic<bool> table_ready{false};

// The scratch state of the calling thread. Trivial type, constant initialization: no
// initialization code on the first access and no destructor (L9), and it stays usable even after
// the thread_local objects of the thread have been destroyed (L2).
struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because the workers of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A state of an earlier generation has been released by shutdown(), and its address may belong
    // to a state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The scratch state of the calling thread, created at the first use in the thread. Fast path: one
// thread-local read and one atomic load, no lock. Uses the explicit-state interface of xlib, whose
// temp_alloc() and temp_free() may be called in any thread, and never the convenience interface,
// whose thread_init() is not idempotent.
inline xlib::State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // First use in this thread, or first use after shutdown().
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!table_ready.load(std::memory_order_relaxed)) {
      xlib::fill_tables();  // table_ready says no table exists; fill_tables() would not check
      table_ready.store(true, std::memory_order_release);
    }
    xlib::State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. May be called from any thread, in any order, without any
// per-thread preparation by the caller.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// Releases what the computing layer holds in xlib: the scratch states of all threads and the
// global table.
// Optional. Precondition: no other thread is inside the computing layer, now or until shutdown()
// returns; the layer cannot check this. Typically called once, at the end of main, after all the
// threads that use the layer have been joined, or are idle workers of a pool.
// Without the call nothing is lost: the states stay reachable from the layer until the process
// ends, because a state is only memory. The states of threads that are still running when the
// process exits are intentionally left.
// The layer can be used again after the call: the first use creates the table and new states.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (detail::table_ready.load(std::memory_order_relaxed)) {
    xlib::free_tables();
    detail::table_ready.store(false, std::memory_order_release);
  }
}

}  // namespace engine

#endif
