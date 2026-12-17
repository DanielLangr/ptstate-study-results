// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface without explicit state: the library provides the table and the scratch state itself. The
// table is the one global table, shared by all threads, and each thread has its own scratch state, so
// a state is never used by two threads at the same time.
inline long compute(long x);

// Releases what the library holds: the global table and the per-thread scratch states. Programs call
// it once, at their end (see README.md).
inline void shutdown();

namespace detail {

// Per-thread scratch data of one user of the stateless interface: one entry per thread. The registry
// is looked up by OS thread id, and an id is unique among the threads that are alive, so a state is
// used only by the thread that owns its entry -- and, after that thread ends, by the thread that
// later receives the same id. A state is never used by two threads at the same time.
struct ThreadData {
  ThreadData* next;  // next registered thread; written once, before the entry is published
  int tid;           // OS thread id (probe_tid) of the owning thread
  State state;       // scratch state of the thread
  explicit ThreadData(int tid_);
};

// Everything the library holds: the single global table and the registry of the per-thread scratch
// data. It lives on the heap, is created on the first call of the stateless interface, and is
// released by shutdown(). The only objects with static storage duration are the pointer to it and
// the locks, so nothing is destroyed at process exit or dlclose that shutdown() has not released.
struct Library {
  std::mutex mutex;              // serializes insertions into the registry
  Table table;                   // the single global table
  std::atomic<ThreadData*> head; // head of the append-only registry
  Library();
};

inline ThreadData::ThreadData(int tid_) : next(nullptr), tid(tid_) {}

inline Library::Library() : head(nullptr) {}

inline std::atomic<Library*>& handle() {
  static std::atomic<Library*> library{};  // trivially destructible: nothing to release at exit or dlclose
  return library;
}

// Locks that serialize the creation of the library and its release, so that the two never happen at
// the same time. Neither is held when a program ends or the shared library is unloaded.
inline std::mutex& creation_lock() {
  static std::mutex lock;
  return lock;
}

// The library instance, created on first use.
inline Library& library() {
  Library* l = handle().load(std::memory_order_acquire);
  if (l == nullptr) {
    std::lock_guard<std::mutex> guard(creation_lock());
    l = handle().load(std::memory_order_acquire);
    if (l == nullptr) {
      l = new Library();  // builds the table
      handle().store(l, std::memory_order_release);
    }
  }
  return *l;
}

// The OS thread id of the calling thread, cached per thread. The id is a property of the thread, not
// of the library, so a cached value stays valid for that thread across the whole lifetime of the
// thread, in particular after the shared library is unloaded and loaded again.
inline int thread_id() {
  static thread_local int tid = probe_tid();
  return tid;
}

// The calling thread's entry in the registry, created on the thread's first use.
inline ThreadData& entry(Library& lib) {
  int tid = thread_id();
  for (ThreadData* e = lib.head.load(std::memory_order_acquire); e != nullptr; e = e->next)
    if (e->tid == tid) return *e;
  std::lock_guard<std::mutex> guard(lib.mutex);
  for (ThreadData* e = lib.head.load(std::memory_order_relaxed); e != nullptr; e = e->next)
    if (e->tid == tid) return *e;
  ThreadData* e = new ThreadData(tid);  // builds the state of the thread
  e->next = lib.head.load(std::memory_order_relaxed);
  lib.head.store(e, std::memory_order_release);  // publishes the entry
  return *e;
}

}  // namespace detail

inline long compute(long x) {
  detail::Library& lib = detail::library();
  detail::ThreadData& e = detail::entry(lib);
  return detail::compute_with(&e.state, &lib.table, x);
}

inline void shutdown() {
  std::lock_guard<std::mutex> guard(detail::creation_lock());
  detail::Library* lib = detail::handle().exchange(nullptr, std::memory_order_acq_rel);
  if (lib == nullptr) return;
  // No thread is using the library, so the registry can be walked and destroyed.
  for (detail::ThreadData* e = lib->head.load(std::memory_order_relaxed); e != nullptr;) {
    detail::ThreadData* next = e->next;
    delete e;  // destroys the state of the thread
    e = next;
  }
  delete lib;  // destroys the table
}

}  // namespace numkit

#endif
