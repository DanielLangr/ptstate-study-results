// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// Management of the xlib objects:
//   - The xlib scratch states are owned by this layer through xlib's explicit-state interface
//     (temp_alloc, temp_free, compute(x, state)); the convenience interface is not used.
//   - A state is built at most once per use of an API-level thread: host_thread_begin() and evaluate()
//     create it on demand, idempotently, and it is reused for all later calls of the same thread;
//     host_thread_end() releases it, so no state of an API-level thread reaches the next thread,
//     region, or task running on the same OS thread. A state is never used by two threads at the same
//     time: each OS thread reaches only its own state, through its own thread-local slot.
//   - Every state stays in a registry, so host_main_end() releases the states of ALL threads, including
//     the workers of a runtime that do not end before the process does; the state of a thread that ends
//     without a host_thread_end() is released when the OS thread exits, as a back stop only.
//   - The xlib table is created at first use, under a lock, and released by host_main_end(); at most one
//     table exists at any time, and it exists during every computation.
//
// The library can be used again after host_main_end(): the generation counter tells the threads that
// their states were released, and they create new ones. Nothing that must happen depends on a
// thread-exit hook or on static destruction: the registry, the table, and the states are allocated with
// new, and nothing is destroyed during static destruction.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {
namespace {

using State = xlib::State;  // scratch state of xlib, opaque here

// why: marks the states created before the last host_main_end(). The slots of the other threads still
// point at the released states, whose addresses may belong to new states of other threads by now; the
// counter tells those threads to create new states and keeps the layer usable after host_main_end().
// A std::atomic of a trivial type has no destructor, so it is valid for the whole life of the process,
// also during static destruction (L5).
inline std::atomic<long> generation{0};

// The xlib table exists at this moment. xlib's fill_tables() does not check whether a table exists
// already, so this flag, under the lock of the registry, is what keeps the number of tables at one.
inline std::atomic<bool> table_ready{false};

// why a registry: every state stays reachable from this layer, so one thread can release the states of
// all threads, including the workers of a runtime that do not end before the process does, and no state
// is lost (L2).
// why "new" and never deleted: the thread-exit hooks of the workers of a runtime may run after the
// static objects of the program have been destroyed (L5).
// A static library linked into several shared libraries with hidden symbols keeps one copy of this
// registry per copy of this header; each copy is managed by its own host_main_end() (L10).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the xlib table
  std::unordered_set<State*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g. when the layer is used from a static destructor after main; it holds no pointer
// that outlives the thread. Trivial type, constant initialization: no initialization code on access
// (L9).
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the calling thread, if it is still in this generation and still in the registry;
// the lock of r is held. A state released already, by an earlier host_thread_end() or by
// host_main_end(), is not released again (its address may belong to a new state of another thread by
// now, which is what the generation check detects).
void release_slot(Registry& r) {
  if (slot.state == nullptr) return;
  if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
    xlib::temp_free(slot.state);
  slot.state = nullptr;
}

// Releases the state of the calling thread when the OS thread exits, for the threads that end without a
// host_thread_end(). This only saves memory early; nothing depends on it, because threads of a runtime
// may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    release_slot(r);
  }
};

// The scratch state of the calling thread: created at its first use (or first use after
// host_main_end()), kept until host_thread_end() or the end of the thread, and registered so that it
// can be released from any other thread. Fast path: no lock.
State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.state != nullptr && slot.gen == generation.load(std::memory_order_acquire))
      return slot.state;  // the state was created meanwhile by another use in this thread
    State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

// The xlib table must exist during every computation: it is built at first use, under the lock (this is
// the only place that builds it), and released by host_main_end(). It is not built in the per-thread
// functions (L6): they may run in threads that no other thread finalizes for.
void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_ready.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_ready.store(true, std::memory_order_release);
  }
}

}  // namespace

// By a thread before it starts to use the layer (the main thread before its first use, every thread of
// an OpenMP parallel region, every thread a front end creates, the start of every task where the threads
// are out of reach). Idempotent: a second call in a use that has begun and not yet ended, for example
// in the primary thread of a team, creates no second state (L6). No OpenMP construct, no global init
// inside.
inline void host_thread_begin() { (void)own_state(); }

// By the same thread when that use ends: releases the state of this use, so it does not reach the next
// thread, parallel region, or task that runs on the same OS thread (L7). Idempotent.
inline void host_thread_end() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  release_slot(r);
}

// By the main thread, once, at the end of main, after its own host_thread_end(), when all other threads
// that use the layer have been joined or are idle workers of a runtime. Releases the states of ALL
// threads and the xlib table; a use after the call creates new ones (generation counter).
// Precondition: no other thread is inside the layer, now or until this returns. The layer cannot check
// this. Without the call nothing is lost: the states stay reachable from the layer until the process
// ends. The layer can be used again after the call, also from a static destructor after main.
inline void host_main_end() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (table_ready.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  ensure_table();
  return xlib::compute(x, own_state());
}

}  // namespace engine

#endif
