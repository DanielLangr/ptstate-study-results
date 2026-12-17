// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// The library is usable in two ways:
//
//   - Existing (OpenMP) programs: global_init() in main, thread_init()/thread_fini() around the use of
//     each thread, thread_fini()/global_fini() at the end of main. A thread_init() in a thread that has
//     a state already leaves the state in place.
//
//   - New programs: global_init() in main, compute() from any thread -- std::thread, std::async,
//     POSIX threads, OpenMP teams, oneTBB tasks, the parallel algorithms -- without any per-thread
//     calls. When every thread that uses the library has been joined or is an idle worker of a runtime,
//     global_fini() may be called at the end of main; a program that cannot guarantee that does not
//     call it.
//
// For both, no state or table is left behind: the state of a thread is destroyed when the thread ends
// (or when the thread, or the library, releases it), the rest of the states and the table at
// global_fini(), and anything still left at process exit or when the shared library is unloaded. The
// library may be used again after global_fini(): the table and the states are rebuilt lazily. At most
// one table exists at any time, a state is built once per lifetime of its thread and reused from call
// to call, and it is never used by two threads at the same time.
//
// The whole table-and-state protocol runs under one mutex: global_fini() is documented to be called
// only when no other thread is using the library, and compute() holds the lock for the whole use.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <mutex>

#include "state.hpp"

namespace tabkit {

namespace detail {

// Lock protecting the table slot and the list of states. compute() holds it for the whole use, so two
// threads can never use the same state at the same time and a table is never destroyed under a user of
// it.
inline std::mutex& mutex() {
  static std::mutex m;
  return m;
}

class Tls;  // per-thread control block, defined below

// Slot of one state in the global list: which thread it belongs to and its state.
struct Slot {
  Slot* next = nullptr;
  Tls* tls = nullptr;
  State* state = nullptr;
};

// The global list of the states of all threads that have one.
struct Registry {
  Slot* head = nullptr;
  void insert(Slot* s) {
    s->next = head;
    head = s;
  }
  void remove(Slot* s) {
    for (Slot** p = &head; *p; p = &(*p)->next)
      if (*p == s) {
        *p = s->next;
        return;
      }
  }
  // Releases the states of every thread that still has one. The threads' per-thread slots are reset,
  // so their next use of the library builds new states.
  void sweep();
  // Releases what was never released: at process exit, the states of threads that ended without their
  // per-thread cleanup running, and in a shared library that is unloaded, the states of threads that
  // outlive the dlclose.
  ~Registry() {
    std::lock_guard<std::mutex> l{mutex()};
    sweep();
  }
};

inline Registry& registry() {
  static Registry r;
  return r;
}

// Per-thread control block. Built when the thread first touches the library, and its destructor runs
// when the thread ends, whatever the threading API that created it.
class Tls {
 public:
  Slot* slot = nullptr;  // the thread's slot in the global list, or none

  Tls() = default;
  ~Tls() {
    Slot* s = nullptr;
    {
      std::lock_guard<std::mutex> l{mutex()};
      s = slot;
      slot = nullptr;
      if (s) registry().remove(s);
    }
    if (s) {
      delete s->state;
      delete s;
    }
  }
  Tls(const Tls&) = delete;
  Tls& operator=(const Tls&) = delete;
};

inline thread_local Tls tls;

// The body of sweep() is here, after Tls is complete.
inline void Registry::sweep() {
  while (Slot* s = head) {
    head = s->next;
    s->tls->slot = nullptr;
    delete s->state;
    delete s;
  }
}

// The slot of the calling thread's state, building it with its state on first use and reusing it
// afterwards. Call with the lock held.
inline Slot* ensure_state(Tls& t) {
  if (t.slot) return t.slot;
  Slot* s = new Slot;
  s->tls = &t;
  s->state = new State;
  t.slot = s;
  registry().insert(s);
  return s;
}

// The single table. Built on first use, destroyed by global_fini() and rebuilt lazily if the library
// is used again; the last one is destroyed when the process ends or the shared library is unloaded.
inline Table*& table_slot() {
  struct Box {
    Table* t = nullptr;
    ~Box() {
      std::lock_guard<std::mutex> l{mutex()};
      delete t;
      t = nullptr;
    }
  };
  static Box box;
  return box.t;
}

}  // namespace detail

// Builds the global table, if there is none yet. Call once, in main, before any other function.
inline void global_init() {
  std::lock_guard<std::mutex> l{detail::mutex()};
  if (!detail::table_slot()) detail::table_slot() = new Table;
}

// Releases the global table and the states of every thread. Call once, at the end of main, when every
// other thread that uses the library has been joined or is an idle worker of a runtime. The library
// may be used again afterwards: the table and the states are rebuilt on first use.
inline void global_fini() {
  std::lock_guard<std::mutex> l{detail::mutex()};
  detail::registry().sweep();
  if (Table* t = detail::table_slot()) {
    detail::table_slot() = nullptr;
    delete t;
  }
}

// Builds the scratch state of the calling thread, if it has none. A call in a thread that has a state
// already leaves the state in place.
inline void thread_init() {
  std::lock_guard<std::mutex> l{detail::mutex()};
  detail::ensure_state(detail::tls);
  if (!detail::table_slot()) detail::table_slot() = new Table;
}

// Releases the scratch state of the calling thread, if it has one. Call when the thread no longer uses
// the library; the next use of the library by the thread builds a new state.
inline void thread_fini() {
  detail::Slot* s = nullptr;
  {
    std::lock_guard<std::mutex> l{detail::mutex()};
    if (detail::tls.slot) {
      s = detail::tls.slot;
      detail::tls.slot = nullptr;
      detail::registry().remove(s);
    }
  }
  if (s) {
    delete s->state;
    delete s;
  }
}

// 2 * x + 1, computed with the scratch state of the calling thread and the global table. May be called
// from any thread, concurrently; the thread's state and the table are built on first use.
inline long compute(long x) {
  std::lock_guard<std::mutex> l{detail::mutex()};
  detail::Slot* s = detail::ensure_state(detail::tls);
  if (!detail::table_slot()) detail::table_slot() = new Table;
  return detail::compute_with(s->state, detail::table_slot(), x);
}

}  // namespace tabkit

#endif
