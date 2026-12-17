// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
//
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// evaluate() may be called from threads of any origin, concurrently: the main thread, the threads and
// tasks of OpenMP (any compiler, any runtime), std::thread, std::async, POSIX threads, tasks of oneTBB,
// and the parallel algorithms of the C++ standard library. It is fully self-sufficient: it needs no
// per-thread calls from the front end to be correct. Each OS thread keeps its own scratch state of xlib,
// built at the first use in that thread and reused for all later calls in it.
//
// The state is owned by the computing layer and kept in a registry, so it can be released by
// host_main_end() for every thread, including pool threads that never end, and by the owning thread at
// thread exit. All storage with a lifetime that outlives any thread is allocated with `new` and never
// deleted, so it stays valid during static destruction and in threads that end late.
//
// xlib is used only through its interface with explicit state (temp_alloc/temp_free/compute(x, state)):
// a state is never shared between threads, and the table is created once and read by xlib itself, so no
// extra synchronization is needed around the computation.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

using State = xlib::State;

// Registry of the states that exist, plus the lock that guards the table. The pointer to a heap object
// that is never deleted: a worker thread may run its thread-exit hook (and touch the registry) after the
// process has returned from main and the static objects are gone.
struct Registry {
  std::mutex m;
  std::unordered_set<State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// The xlib table is built once at first use and released only by host_main_end(). At most one exists at
// any time; fill_tables() is not called twice before the table is freed. `table_ready` has no destructor,
// so it is valid for the whole life of the process.
inline std::atomic<bool> table_ready{false};

// Bumped by host_main_end(): the slots of the other threads still point at the released states; the
// counter tells them to build new ones, which keeps the computing layer usable after host_main_end().
inline std::atomic<long> generation{0};

// The per-thread slot: a trivial type with constant initialization and no destructor, so it stays usable
// after the thread_local objects of the thread have been destroyed (use after main, from a static
// destructor). It holds the pointer; the owner below only releases it early at thread exit.
struct Slot {
  State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the calling thread when the OS thread exits. This only frees memory early:
// nothing depends on it, because the threads of a runtime may end during process exit or never (their
// states are released by host_main_end() instead). The generation check makes it a no-op when
// host_main_end() has already released the state.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;
  }
};

inline void ensure_table() {
  if (table_ready.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(registry().m);
  if (!table_ready.load(std::memory_order_relaxed)) {
    xlib::fill_tables();
    table_ready.store(true, std::memory_order_release);
  }
}

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
inline State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::lock_guard<std::mutex> lock(registry().m);
    State* s = xlib::temp_alloc();
    registry().states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  detail::ensure_table();
  return xlib::compute(x, detail::own_state());
}

// The computing layer is self-sufficient; these calls make no difference to its correctness. They are
// kept because the front ends make them, per README.md.
inline void host_thread_begin() {}
inline void host_thread_end() {}

// Releases the states of all threads and the table of xlib.
// Precondition: no other thread is inside the computing layer, now or until this returns. The layer
// cannot check this; the front end calls it only when all its threads that used the layer have been
// joined or are idle workers of a runtime (README.md). The layer can be used again afterwards. Without the
// call nothing is lost: the states stay reachable from the layer until the process ends, and the states of
// threads that are still running when the process exits are left on purpose.
inline void host_main_end() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (detail::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (detail::table_ready.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
}

}  // namespace engine

#endif
