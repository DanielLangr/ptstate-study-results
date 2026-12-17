// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() from whatever threads they have (OpenMP, std::thread, pthreads, or a
// pool) and call shutdown() once, at the end of main, when no other thread is computing; see
// README.md. No other call is needed: each thread gets the scratch state it uses at its first use,
// and the global table of xlib is created at the first use, so the functions are safe to call from
// several threads at once (guidelines L1-L5 and L9).
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

// 2 * x + 1, computed with xlib. Callable from any thread, in any number of threads; the first call
// prepares xlib.
inline long evaluate(long x);

// Releases what the computing layer holds in xlib: the states of all threads and the global table.
// Precondition: no other thread is inside the computing layer, now or until shutdown() returns; the
// computing layer cannot check this. Typically called at the end of main, after the threads that use
// the computing layer have been joined or are idle workers of a pool.
// The call is safe to omit: the states and the table are only memory, and they stay reachable from
// the computing layer until the process ends. The states of threads that are still running when the
// process exits are intentionally left.
// The computing layer can be used again after the call. Before a shared library that contains it is
// unloaded with dlclose, the call must have been made.
inline void shutdown();

namespace detail {

// why a registry: every state stays reachable from the computing layer, so one thread can release the
// states of all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the
// static objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states and the creation and release of the table
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;  // valid for the whole life of the process (L5)
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g. when the computing layer is used from a static destructor after main (L2).
struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // trivial type, constant initialization (L9)

// incremented by shutdown(): the slots of the other threads still point to the released states, and
// the counter tells them to create new ones, which makes the computing layer usable again. It does
// NOT make shutdown() safe while another thread is inside the computing layer (L3).
inline std::atomic<long> generation{0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by shutdown(), and
    // its address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// why an atomic of a trivial type: it has no destructor, so it is valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
// why: the global table is created at first use under the lock, not in an exported per-thread
// function and not in an OpenMP construct (L2, L6).
inline std::atomic<bool> table_ready{false};

inline void ensure_table() {
  if (!table_ready.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(registry().m);
    if (!table_ready.load(std::memory_order_relaxed)) {
      xlib::fill_tables();
      table_ready.store(true, std::memory_order_release);
    }
  }
}

// The scratch state of the calling thread, created at the first use in the thread. Fast path: one
// atomic load and one thread-local read, no lock.
inline xlib::State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after shutdown()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    xlib::State* s = xlib::temp_alloc();
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::own_state());
}

inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (detail::table_ready.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
}

}  // namespace engine

#endif
