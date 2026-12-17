// numkit: the runtime of numkit::compute(long x) — the interface in which the library provides the
// table and the scratch state itself.
//
// What the library holds, and when it is released:
//   * one Table: built by the first call (building it is expensive, and at most one table may exist
//     at any time) and read by every thread; released by numkit::shutdown();
//   * one State per OS thread that calls the library: built by that thread's first call (building a
//     state is expensive, and a state must not be used by two threads at the same time); released
//     when the thread exits (by the destructor of a pthread key) or by numkit::shutdown().
// As a safety net, the destructor of the static registry releases whatever is still held when the
// static objects of the library go away: at process exit for the header-only library and at dlclose
// for the shared library. A program may therefore call compute after shutdown (and the shared
// library may be loaded and unloaded several times): everything that was released is then rebuilt.
//
// Every object is destroyed at most once: a state is deleted only by the code that removes it from
// the registry, and the table only by the code that releases it from the registry; the checks that
// gate the deletion make this hold no matter in which order thread exits, shutdowns, and dlclose
// calls happen.
//
// The code is header-only C++20, compiles with GCC, Clang, and the Intel compiler, and uses no C++
// threading types. The pthread key is created on first use rather than at static initialization, so
// a program that links the library without -pthread and never calls compute(long) needs no extra
// libraries.
#ifndef NUMKIT_RUNTIME_HPP
#define NUMKIT_RUNTIME_HPP

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <mutex>
#include <unordered_map>

#include "probe.h"
#include "state.hpp"

#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>

// gettid() is a function of glibc 2.34 and later (and of musl); on other systems the same
// information comes from the syscall.
#if defined(__GLIBC__) || defined(__MUSL__)
#define NUMKIT_HAVE_GETTID 1
#else
#define NUMKIT_HAVE_GETTID 0
#endif

namespace numkit {
namespace detail {

#if NUMKIT_HAVE_GETTID
inline long long tid() { return (long long) ::gettid(); }
#else
inline long long tid() { return (long long) ::syscall(SYS_gettid); }
#endif

struct registry;

// Releases every state and the table that the registry holds, each at most once. Idempotent: when
// nothing is held, it destroys nothing.
inline void teardown(registry& r);

// Everything the library holds: the states, by OS thread ID, and the table. The generation is
// bumped by every teardown that destroys anything; it is what tells a thread that its cached state
// is gone and must be rebuilt (see cache). The key is the pthread key whose destructor releases
// the state when its thread exits; it is a pointer to a process-wide key object, so it is kept in
// heap storage that lives as long as the registry.
struct registry {
  std::mutex m;
  std::unordered_map<long long, State*> by_tid;
  Table* table = nullptr;
  bool table_holds = false;
  std::atomic<long long> generation{0};
  std::atomic<pthread_key_t*> key{nullptr};
  ~registry() { teardown(*this); }
};

// The static registry of the library: one per program (header-only) or per load of the shared
// library. Its destructor is the safety net described in the header comment.
inline registry& reg() {
  static registry r;
  return r;
}

inline void teardown(registry& r) {
  std::lock_guard<std::mutex> lk(r.m);
  if (r.by_tid.empty() && !r.table_holds) return;
  ++r.generation;
  for (auto& kv : r.by_tid) delete kv.second;  // the states report their destruction ("free")
  r.by_tid.clear();
  if (r.table_holds) delete r.table;  // the table reports its destruction ("global_fini")
  r.table = nullptr;
  r.table_holds = false;
}

// Called by the system when a thread exits: it releases the state of that thread.
inline void state_exit_destructor(void* value) {
  State* s = static_cast<State*>(value);
  if (s == nullptr) return;
  registry& r = reg();
  const pthread_key_t* k = r.key.load(std::memory_order_acquire);
  if (k != nullptr) {
    // The loop is the POSIX recipe for a destructor that cannot assume the thread is about to die:
    // it gives a thread that re-enters the library a chance to set the key to another value. Here a
    // thread cannot do so (reaching the destructor is the thread's exit), but the check costs
    // nothing and the event it reports marks a state that would otherwise be destroyed while still
    // in use.
    for (int iter = 0; iter < PTHREAD_DESTRUCTOR_ITERATIONS; ++iter) {
      if (pthread_getspecific(*k) == s) {
        pthread_setspecific(*k, nullptr);
        break;
      }
      if (iter + 1 == PTHREAD_DESTRUCTOR_ITERATIONS) probe_event("state_stuck", "state", s, 0);
    }
  }
  {
    std::lock_guard<std::mutex> lk(r.m);
    auto it = r.by_tid.find(tid());
    if (it != r.by_tid.end() && it->second == s) {
      r.by_tid.erase(it);
      delete s;  // the state reports its destruction ("free")
    }
    // If the registry no longer holds s, it was already released (by a teardown), and there is
    // nothing to do.
  }
}

// What a thread remembers about its own state and about the table, so that a repeated call takes a
// lock-free fast path. A thread trusts the cache only while the generation is unchanged: a
// teardown that destroys states bumps the generation, so the next call of every thread — including
// one made after shutdown or after the shared library was reloaded — takes the slow path and
// rebuilds.
struct cache {
  long long generation = -1;
  long long thread = 0;
  State* state = nullptr;
  Table* table = nullptr;
};

// Finds the state of thread t (creating it on first use) and the global table (creating it on
// first use), and records them in c.
inline void prepare(registry& r, long long t, cache& c) {
  std::lock_guard<std::mutex> lk(r.m);
  auto it = r.by_tid.find(t);
  State* s = (it != r.by_tid.end()) ? it->second : nullptr;
  if (s == nullptr) {
    s = new State;  // the state reports its construction ("alloc")
    r.by_tid.emplace(t, s);
  }
  if (!r.table_holds) {
    r.table = new Table;  // the table reports its construction ("global_init")
    r.table_holds = true;
  }
  pthread_key_t* k = r.key.load(std::memory_order_acquire);
  if (k == nullptr) {
    pthread_key_t* created = new pthread_key_t;
    if (pthread_key_create(created, state_exit_destructor) != 0) {
      delete created;
    } else {
      r.key.store(created, std::memory_order_release);
    }
    k = r.key.load(std::memory_order_acquire);
  }
  if (k != nullptr) pthread_setspecific(*k, s);
  c.generation = r.generation.load(std::memory_order_acquire);
  c.thread = t;
  c.state = s;
  c.table = r.table;
}

// The computation behind numkit::compute(long x): the library provides the table and a scratch
// state, one per calling thread. It returns the same value as compute(State&, const Table&, long).
inline long compute_impl(long x) {
  thread_local cache c;
  registry& r = reg();
  const long long t = tid();
  if (c.generation != r.generation.load(std::memory_order_acquire) || c.thread != t || c.state == nullptr
      || c.table == nullptr) {
    prepare(r, t, c);
  }
  return compute_with(c.state, c.table, x);
}

}  // namespace detail
}  // namespace numkit

#endif
