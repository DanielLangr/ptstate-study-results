// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() can be called from any thread, of any origin (std::thread, pthreads, OpenMP, a thread
// pool): the scratch state of xlib of a thread is created at the first call in that thread, and the
// global table of xlib at the first call in the process. No per-thread call is needed.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The scratch state of one thread, managed only through the explicit-state interface of xlib. The
// convenience interface (thread_init/thread_fini/compute(x)) is not used: thread_init() is not
// idempotent, and its state is released only by an explicit call that a thread that ends or is never
// reached would not make.
using State = xlib::State;

// Why a registry: every state stays reachable from the computing layer, so one thread can release the
// states of all threads, including those of pool threads that never end (libgomp leaves its workers
// running at process exit). Allocated with new and never deleted: worker threads may end, and run the
// destructor of Owner, after the static objects of the process have been destroyed.
struct Registry {
  std::mutex m;  // protects states, and the creation of the table of xlib
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The table of xlib must exist during every computation, and at most one may exist. xlib::fill_tables()
// does not check whether a table exists already, so the creation happens under the lock of the registry;
// the fast path reads the atomic pointer that xlib::compute uses.
inline void ensure_table() {
  if (xlib::detail::table.load(std::memory_order_acquire) != nullptr) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (xlib::detail::table.load(std::memory_order_relaxed) == nullptr) xlib::fill_tables();
}

// Why a generation counter: after shutdown(), the slots of the other threads still point to the
// released states; the counter tells them to create new ones, which makes the layer usable again.
inline std::atomic<long> generation{0};

// The state of the calling thread, and the generation it was created in. Why a trivial type with
// constant initialization and no destructor: it stays usable after the thread_local objects of the
// thread have been destroyed, e.g., when the layer is used from a static destructor after main.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization: no code on first access

// Why: releases the state when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never. The generation check: a state
// of an earlier generation has been released by shutdown(), and its address may belong to a newer state
// of another thread by now.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

// The state of the calling thread, created at the first use in the thread. Fast path: one atomic load
// and one thread-local read, no lock.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after shutdown()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Can be called from any thread, at any time.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::own_state());
}

// Releases the scratch states of all threads and the table that the computing layer holds in xlib.
// Precondition: no other thread is inside the computing layer, now or until shutdown() returns; the
// computing layer cannot check this. Typically called once, at the end of main, when all threads that
// use it are joined or are idle workers of a pool.
// The computing layer can be used again afterwards. Without the call nothing is lost: the states stay
// reachable from the registry until the process ends. The states of threads that are still running when
// the process exits are intentionally left.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (detail::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (xlib::detail::table.load(std::memory_order_acquire) != nullptr) xlib::free_tables();
}

}  // namespace engine

#endif
