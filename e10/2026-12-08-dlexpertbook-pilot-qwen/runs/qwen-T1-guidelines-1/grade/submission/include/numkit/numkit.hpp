// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// ---- the table and the scratch state of the calling thread, owned by the library -------------------------
//
// compute(x) uses the global table and the state of the calling OS thread. The library builds the table
// once, at first use, and builds the state of a thread once, at its first use, and reuses it from call to
// call; a state is kept in a thread-local slot, so it is never used by two threads at the same time. The
// state of a thread is released when the use of the thread ends (host_thread_end) and, together with the
// table, everything that is not released that way at host_main_end. The states stay reachable from the
// library, in the registry, so that a state can be released from host_main_end even if its thread is still
// running, and so that nothing is released twice.

namespace detail {

// why "new" and never deleted: a thread may end, and run the destructor of its owner, after the static
// objects of the program have been destroyed; a registry with a destructor would then be used destroyed.
struct Registry {
  std::mutex m;  // protects states and table
  std::unordered_set<State*> states;
  Table* table = nullptr;
  // atomic: it is read without the lock, in the fast path of own_state, and raised by host_main_end.
  std::atomic<long> generation{0};
};
inline Registry& registry() {
  static Registry* const r = new Registry;
  return *r;
}

// The slot of the calling thread. why a trivial type with constant initialization and no destructor: it
// stays usable for the whole life of the thread, also after the thread_local objects with destructors of
// the thread have been destroyed (a use from a static destructor, a worker that ends during process exit),
// and it holds no pointer that is destroyed with the thread: it points into the registry.
struct Slot {
  State* state;
  long generation;
};
inline Slot& slot() {
  static thread_local Slot s = {nullptr, 0};
  return s;
}

// Release the state of the calling thread: remove it from the registry and destroy it. Idempotent: a
// state that is no longer in the registry (released by a preceding host_thread_end or by host_main_end)
// is not destroyed again.
inline void release_own_state() {
  Slot& s = slot();
  State* st = s.state;
  long gen = s.generation;
  s.state = nullptr;
  if (st == nullptr) return;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // why the generation check: a state of an earlier generation was already released by host_main_end, and
  // its address may now belong to a state of another thread.
  if (gen == r.generation.load(std::memory_order_relaxed) && r.states.erase(st) != 0) delete st;
}

// why an owner with a destructor: it releases the state when the OS thread ends, as a backstop for a
// thread that ends without its use having been ended (and for a use after host_main_end, at the end of
// the main thread). Nothing that must happen depends on it: the releases that the host relies on happen
// in host_thread_end and host_main_end, which run while every object of the library is still alive.
struct Owner {
  ~Owner() { release_own_state(); }
};

// The state of the calling thread: built on the first use of the thread or after host_main_end, and
// reused until it is released, so that no state is built for a call when the slot already holds one.
inline State& own_state() {
  Slot& s = slot();
  // Fast path: one atomic load and one thread-local read, no lock.
  if (s.state == nullptr || s.generation != registry().generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after host_main_end
    thread_local Owner owner;  // backstop at thread exit; constructed once per thread, on the build path
    (void)owner;
    State* st = new State;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(st);
    // the slot is set only after the state is in the registry: a state is visible from the slot only
    // while it can be found in the registry.
    s = {st, r.generation.load(std::memory_order_relaxed)};
  }
  return *s.state;
}

// The global table: built once, at first use, under the lock, and released only by host_main_end, so that
// at most one table exists at any time.
inline Table& global_table() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  if (r.table == nullptr) r.table = new Table;
  return *r.table;
}

}  // namespace detail

// The same computation without the table and the state: the library provides the table and the scratch
// state of the calling thread. It may be called from any thread, also concurrently, and returns the same
// value as the function with the explicit arguments.
inline long compute(long x) {
  State& state = detail::own_state();
  Table& table = detail::global_table();
  return detail::compute_with(&state, &table, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
//
// host_thread_begin(): the state of a thread is built on the first use of the thread and reused from
//   call to call, so no per-thread call is needed to build it. The function is idempotent, contains no
//   OpenMP construct, and performs no global initialization: it does nothing.
inline void host_thread_begin() {}

// host_thread_end(): releases the state of the calling thread, so that the state of a thread that ends
//   is destroyed, also when the thread is a worker of a runtime that outlives its tasks or regions and
//   would keep the state alive otherwise. The state is released from the slot of the thread that ends,
//   and the next use of the thread builds a new one. A thread that has no state (it began but did not
//   use the library) is not affected.
inline void host_thread_end() { detail::release_own_state(); }

// host_main_end(): releases the states of all threads and the global table. Precondition: no other thread
//   is inside the library, now or until the call returns; the library cannot check this. It is called
//   once, by the main thread, at the end of main and after its own host_thread_end, when all other
//   threads that used the library have been joined or are idle workers of a runtime, and a program that
//   loaded the shared library with dlopen calls it before dlclose, so that nothing of the library is in
//   use when it is unloaded.
//
// It reaches the state of every thread: a state is visible from the slot of its thread only while it is
// in the registry, and the slot of a thread is set only after the state is in the registry, so at any
// moment every state is either held by a slot or only in the registry. The release here covers the slots
// of threads that do not end before the process does (the workers of libgomp and of oneTBB) and of the
// main thread, as well as any state that the host did not release in host_thread_end; for a state that
// was already released, the release at thread end is a no-op, because the state is not in the registry
// anymore.
//
// The library may be used again after the call: the generation in the registry, which is compared with
// the slot of each thread, tells the slots that their states were released, so that a use after the call
// builds a new state instead of using the released one. A use after the call is a use of a thread, so
// the state that it builds is released when the use of the thread ends or, for a thread that does not
// end, when the main thread ends, at the end of the process.
inline void host_main_end() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why the generation: the slots of the other threads still point to the released states; the
  // generation tells them to build new states, which makes the library usable again.
  r.generation.fetch_add(1, std::memory_order_release);
  Table* t = r.table;
  r.table = nullptr;
  delete t;
}

}  // namespace numkit

#endif
