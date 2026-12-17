// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() from any thread they use, and shutdown() once, at the end of main,
// when no other thread is computing (README.md). No per-thread call is needed: this layer owns
// the per-thread scratch states and the global table of xlib.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// Registry of all states the layer has created, so one thread can release the states of every
// thread, including those of pool threads that never end. Allocated with "new" and never
// destroyed: a thread may end, and run the destructor of Owner, after the static objects of the
// program have been destroyed.
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the xlib table
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Incremented by shutdown(): it invalidates the slots of the other threads, which create new
// states, and makes the layer usable again.
inline std::atomic<long> generation{0};

// The state of the calling thread. A slot of a trivial type with constant initialization,
// without a destructor: it needs no initialization code on access, and it stays usable when the
// thread_local objects of the thread have been destroyed.
struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the thread when the OS thread ends. This only saves memory early;
// nothing depends on it, because threads of a runtime may end during process exit or never.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // The generation check: a state of an earlier generation has been released by shutdown(),
    // and its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The global table of xlib: created at first use, released only by shutdown(). Called with
// registry().m held, so fill_tables() and free_tables() run in one thread at a time.
inline void ensure_table() {
  if (xlib::detail::table.load(std::memory_order_relaxed) == nullptr) xlib::fill_tables();
}

// The state of the calling thread, with the explicit-state interface of xlib: created at first
// use (or at first use after shutdown()). Fast path: one atomic load and one thread-local read.
inline xlib::State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread end
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    ensure_table();
    xlib::State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. It may be called concurrently from threads of any origin
// (std::thread, OpenMP, a pool); the per-thread state is created and released by the layer.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// Releases the states of ALL threads and the global table.
// Precondition: no other thread is inside the layer, now or until shutdown() returns. The layer
//   cannot check that; a thread that computes meanwhile uses a released state or table.
//   Typically called at the end of main, after all threads that use the layer have been joined
//   or are idle workers of a pool.
// The call is optional: without it nothing is lost, because a state and the table are only
//   memory and stay reachable from the layer until the process ends.
// The layer can be used again after the call.
// The states of threads that are still running when the process ends are intentionally left.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  xlib::free_tables();
}

}  // namespace engine

#endif
