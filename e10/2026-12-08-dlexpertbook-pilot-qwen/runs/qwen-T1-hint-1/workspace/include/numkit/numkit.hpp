// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "state.hpp"

#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace numkit {

// Interface with explicit state: the caller provides the table and the scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// ---------------------------------------------------------------------------
// Self-managed interface: the library provides the single table and the
// scratch state of the calling thread. How the constraints of README.md are
// met:
//
// - A thread's state is tracked by an entry in a global registry (keyed by
//   std::thread::id) and by a slot in the thread-local storage of the
//   thread. The slot is a plain pointer: it has no constructor and no
//   destructor, so the library relies on no compiler-specific behavior at
//   thread exit or at dlclose. States are destroyed only by the sweeps
//   below, which run at the calls that host programs make and at process
//   exit. Threads of any runtime (OpenMP teams on any implementation,
//   std::thread, std::async, POSIX threads, oneTBB, the parallel
//   algorithms of the C++ standard library) go through the same path.
// - A thread that ends a use and later begins a new one (a worker of
//   successive OpenMP parallel regions) keeps its state: host_thread_end
//   does not destroy it, so a state is built once per thread and reused
//   from call to call.
// - A state is never destroyed while its owner could still be using it. A
//   sweep first retires a state (takes it out of the registry without
//   destroying it; it stays valid) and destroys it only at the next sweep,
//   by which time the owner has obtained a replacement or is idle.
// - host_main_end() retires every state except the one of the calling
//   (main) thread and keeps the table, because the library may still be
//   used after the call, as README.md allows. The table is destroyed only
//   at the last sweep.
//
// The last sweep runs in the destructor of a function-local static. The
// static is created by the first call of any function of the library, so
// the sweep is in place whenever a state or the table can exist; it runs at
// process exit for a header-only program, and at process exit or at
// dlclose for the shared library.

inline void sweep(bool keep_current, bool final);

struct Registry {
  std::mutex mu;
  std::unordered_map<std::thread::id, State*> live;    // the state of each using thread
  std::vector<State*> retired;                         // taken, not yet destroyed
  Table* table = nullptr;                              // the single table, or null
  // The last sweep. Declared last, so it is destroyed first, while the
  // other members are still alive: it runs when this instance of the
  // library goes away (process exit, or dlclose of the shared library)
  // and destroys every state and the table that still exist.
  struct Final {
    ~Final() {
      sweep(false, false);  // destroy what host_main_end retired; retire the rest
      sweep(false, true);   // destroy the rest and the table
    }
  } final;
};

Registry& registry() {
  // One instance per program, and one per loaded copy of the library.
  static Registry r;
  return r;
}

// The thread-local slot of the calling thread. Inline variable: one per
// program (or per loaded copy of the library), visible from every
// translation unit that includes this header. Plain pointer: it has no
// constructor and no destructor.
inline thread_local State* tls_state = nullptr;

// One sweep. First destroys the states retired by the previous sweep (their
// owners cannot reference them any more: they have obtained a replacement or
// are idle). Then retires all live states, keeping the one of the calling
// thread when keep_current is true. Finally, at the last sweep, destroys
// the table. The states retired by this sweep are destroyed at the next one.
inline void sweep(bool keep_current, bool final) {
  Registry& r = registry();
  std::thread::id current = std::this_thread::get_id();
  std::vector<State*> destroy;
  {
    std::lock_guard<std::mutex> lock(r.mu);
    destroy = std::move(r.retired);
    r.retired.clear();
    if (keep_current) {
      auto it = r.live.find(current);
      if (it != r.live.end()) {
        State* keep = it->second;
        for (auto& kv : r.live)
          if (kv.first != current)
            r.retired.push_back(kv.second);
        r.live.clear();
        r.live.emplace(current, keep);
      } else {
        for (auto& kv : r.live)
          r.retired.push_back(kv.second);
        r.live.clear();
      }
    } else {
      for (auto& kv : r.live)
        r.retired.push_back(kv.second);
      r.live.clear();
    }
  }
  for (State* s : destroy)
    delete s;
  if (final) {
    Table* t = nullptr;
    std::lock_guard<std::mutex> lock(r.mu);
    t = r.table;
    r.table = nullptr;
    delete t;
  }
}

// Arms the last sweep: touching the registry creates its function-local
// static (once, thread-safely), whose destructor is the last sweep; it runs
// when this instance of the library goes away (process exit, or dlclose of
// the shared library) and destroys every state and the table that still
// exist.
inline void arm_final_sweep() { (void)registry(); }

// The live state of the calling thread, built on first use.
inline State* current_state() {
  State* s = tls_state;
  if (s != nullptr && s->magic == PROBE_MAGIC) {
    // Fast path: the slot still holds the live state of this thread?
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mu);
    auto it = r.live.find(std::this_thread::get_id());
    if (it != r.live.end() && it->second == s)
      return s;
  }
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mu);
  std::thread::id id = std::this_thread::get_id();
  auto it = r.live.find(id);
  if (it != r.live.end()) {
    tls_state = it->second;  // the slot was stale (or never set); the entry is always valid
    return it->second;
  }
  State* fresh = new State();
  r.live.emplace(id, fresh);
  tls_state = fresh;
  return fresh;
}

// The single table, built lazily and never destroyed before the last sweep.
inline Table& current_table() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mu);
  if (r.table == nullptr)
    r.table = new Table();
  return *r.table;
}

}  // namespace detail

// Self-managed interface: the table and the scratch state of the calling
// thread are provided by the library. May be called from any thread,
// concurrently.
inline long compute(long x) {
  detail::arm_final_sweep();
  State* s = detail::current_state();
  Table* t = &detail::current_table();
  return detail::compute_with(s, t, x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").

// By a thread before it starts to use the library. Ensures the state of the
// thread exists (built here, or reused if this thread used the library
// before and a sweep did not retire its state in the meantime).
inline void host_thread_begin() {
  detail::arm_final_sweep();
  detail::current_state();
}

// By the same thread when that use ends. Does not destroy the state of the
// thread: the thread may begin a new use (a worker of the next parallel
// region) and its state must then be reused, not rebuilt. The state is
// retired by a sweep, which happens before it can be left behind.
inline void host_thread_end() { detail::arm_final_sweep(); }

// By the main thread at the end of its use, when all other threads that
// used the library have been joined or are idle workers of a runtime.
// Retires the state of every thread but the main thread (it is destroyed at
// the next sweep) and keeps the table and the main thread's state, because
// the library may still be used after this call.
inline void host_main_end() {
  detail::arm_final_sweep();
  detail::sweep(true, false);
}

}  // namespace numkit

#endif
