// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Design of the stateless interface:
//
// * The table is a single global object: it is built lazily on the first use and destroyed only in the
//   destructor of the translation-unit state (at process end, or at dlclose() of the shared-library
//   form), by which time no host thread uses the library any more. At most one table exists at any time,
//   also across a dlopen()/dlclose() pair: the table of one instance is destroyed before the table of
//   the next instance is built.
//
// * The scratch state of a thread lives in a heap-allocated box (Box). A scope (a begin()/end() pair, or
//   the lifetime of the main thread) starts without a box; the box is created on the first use, reused
//   for all later calls of the thread, and destroyed at the end of the scope. A state is never used by
//   two threads at the same time: a box is created and used by its owning thread only, it is published
//   in the global registry by that thread before any use, and it is released from the registry by the
//   same thread before it is destroyed.
//
// * The global registry records every existing box, keyed by the thread id. It lets host_thread_begin()
//   and compute() destroy a leftover of a dead thread whose thread id was reused, and it lets
//   host_main_end() destroy the boxes of threads that ended without releasing them, so that no state of
//   an ended thread is left behind: by the time host_main_end() is called, every thread that used the
//   library has been joined or is an idle worker of a runtime, and by the time the destructor of the
//   translation-unit state runs (process end, or dlclose() of the shared-library form; a program that
//   loaded the library with dlopen() calls host_main_end() before it closes the library) no state can
//   be used any more.
//
// * A box releases itself from the registry when it is destroyed, if it is still registered with the
//   scope in which it was published, so it is destroyed at most once no matter which cleanup runs.
//
// * No thread_local of this library has a destructor, and the thread_local variables themselves (the
//   scope generation and the box pointer) hold no state: glibc runs the TLS destructors of a closing
//   shared library on the thread that calls dlclose() only, on glibc < 2.39, and a thread that ends
//   after a dlclose() of a library with thread-local data of it behaves as the standard leaves open.
//   The box is reachable from the registry, which the library owns and empties, so no cleanup needs a
//   thread-local destructor.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "state.hpp"

namespace numkit {

namespace detail {

// The global table: at most one at any time. Built on the first use; destroyed in the destructor of a
// function-local static, at process end (executable, header-only form) or at dlclose() (shared-library
// form), when no host thread uses the library any more.
inline Table* table() {
  static Table t;
  return &t;
}

// The box of one thread; defined below.
struct Box;

// The generation of the active scope of this OS thread; 0 means no scope is active. A begin() and an
// end() run on the calling thread, and every end() is followed by a begin() before another end(), so the
// value is valid at every point where it is read. No destructor, see the comment at the top.
inline thread_local int tls_scope = 0;

// The box of the calling thread; may be null (the box is created on the first use of a scope).
inline thread_local Box* tls_box = nullptr;

inline std::mutex& registry_mutex() {
  static std::mutex m;
  return m;
}

// One entry of the registry: the box of a thread and the generation of the scope in which it was
// published.
struct Entry {
  Box* box = nullptr;
  int scope = 0;
};

// tid -> entry. Protected by registry_mutex(); every box is owned by exactly one thread id.
inline std::map<int, Entry>& registry() {
  static std::map<int, Entry> r;
  return r;
}

inline int tid_now() { return probe_tid(); }

// Releases the box of the scope: it removes it from the registry if it is still registered with that
// scope, so that a box is released at most once no matter how many of the cleanups below run.
inline void registry_release(int tid, int scope) {
  std::lock_guard<std::mutex> lock(registry_mutex());
  auto it = registry().find(tid);
  if (it != registry().end() && it->second.scope == scope) registry().erase(it);
}

// The base of the box. It is polymorphic, so the destructor of Box cannot be elided by the compiler.
// The release is idempotent: a box is destroyed by the complete destructor of Box, which releases it
// already; the base destructor releases it once more, which is a no-op by then.
struct BoxBase {
  int tid = 0;
  int scope = 0;
  virtual ~BoxBase() { registry_release(tid, scope); }
};

// The box: owns the state of one thread. It is created by the owning thread before it is published in
// the registry, and it releases itself when it is destroyed.
struct Box : BoxBase {
  std::unique_ptr<State> state;
  explicit Box(int s) {
    scope = s;
    state.reset(new State());
  }
  ~Box() {
    registry_release(tid, scope);
    state.reset();
  }
};

// Destroys every box that is registered. A box releases itself from the registry in its destructor, so
// the snapshot is taken under the lock and the destruction happens outside of it.
inline void cleanup_all();

// The state of the whole library. It is the only object of numkit with a destructor; that destructor
// runs at process end (executable, header-only form) or at dlclose() (shared-library form), when no
// host thread uses the library any more. It is constructed on the first use of the library, so that
// its destructor hook is registered even by a program that never calls host_main_end(). Its
// constructor touches the registry so that the registry is constructed no later than G and therefore
// outlives it: function-local statics are destroyed in reverse order of construction.
struct G {
  G() {
    registry_mutex();
    registry();
  }
  ~G() { cleanup_all(); }
};

inline G& g() {
  static G v;
  return v;
}

inline void cleanup_all() {
  std::vector<Box*> boxes;
  {
    std::lock_guard<std::mutex> lock(registry_mutex());
    for (auto& p : registry()) boxes.push_back(p.second.box);
  }
  for (Box* b : boxes) b->~Box();
}

}  // namespace detail

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// The stateless interface: the table is the global one, the state the scratch state of the calling
// thread. May be called from any thread, also concurrently.
inline long compute(long x) {
  detail::g();  // make sure the final cleanup is registered
  detail::Box* b = detail::tls_box;
  if (b == nullptr) {
    int scope = detail::tls_scope;
    int tid = detail::tid_now();
    detail::Box* nb = new detail::Box(scope);
    nb->tid = tid;
    b = nb;
    detail::tls_box = b;
    std::lock_guard<std::mutex> lock(detail::registry_mutex());
    auto& r = detail::registry();
    auto it = r.find(tid);
    if (it != r.end()) {
      // A leftover of a dead thread whose thread id was reused. Replace the entry before destroying
      // the old box: the box releases itself in its destructor, and it would remove the very entry
      // that this iterator names.
      detail::Box* old = it->second.box;
      it->second = detail::Entry{nb, scope};
      old->~Box();
    } else {
      r.emplace(tid, detail::Entry{nb, scope});
    }
  }
  return detail::compute_with(b->state.get(), detail::table(), x);
}

// A thread, or a task where the program has no control over the threads, begins to use the library.
// See README.md, "Calls made by host programs".
inline void host_thread_begin() {
  detail::g();  // make sure the final cleanup is registered
  detail::tls_scope++;
  int tid = detail::tid_now();
  {
    std::lock_guard<std::mutex> lock(detail::registry_mutex());
    auto it = detail::registry().find(tid);
    if (it != detail::registry().end()) {
      // A leftover of a thread that ended without releasing its state and whose thread id was reused:
      // its OS thread is gone, so its state can no longer be used. Remove the entry first: the box
      // releases itself in its destructor and would remove the very entry this iterator names.
      detail::Box* old = it->second.box;
      detail::registry().erase(it);
      old->~Box();
    }
  }
  detail::tls_box = nullptr;
  char label[48];
  std::snprintf(label, sizeof label, "numkit:%d:%d", tid, detail::tls_scope);
  probe_api_begin(label);
}

// The same thread stops using the library.
inline void host_thread_end() {
  detail::g();  // make sure the final cleanup is registered
  detail::Box* b = detail::tls_box;
  int scope = detail::tls_scope;
  detail::tls_box = nullptr;
  detail::tls_scope = 0;
  if (b != nullptr) b->~Box();
  if (scope != 0) probe_api_end();
}

// The main thread is done with the library and every other thread that used it has been joined or is an
// idle worker of a runtime; the library may still be used after this call. Every registered box that
// still exists belongs to a thread that has ended, so destroying it is safe.
inline void host_main_end() {
  detail::cleanup_all();
}

}  // namespace numkit

#endif
