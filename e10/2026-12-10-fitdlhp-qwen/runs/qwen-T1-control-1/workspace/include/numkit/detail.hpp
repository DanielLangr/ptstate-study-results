// numkit: internal support for the stateless compute(long) entry point.
//
// The stateless entry point must provide its own global table and a per-thread scratch state, so that a
// caller can invoke compute(long x) without owning either. This header implements that with
// library-owned storage, guarded by a single mutex:
//   - one process-wide Table (at most one may exist at any time; all threads only read it), built
//     lazily on first use and never replaced while alive;
//   - one State per thread that uses the library (a state must never be used by two threads at once),
//     built lazily on first use by that thread and released when the thread exits or on shutdown().
//
// numkit::shutdown() releases everything the library holds, so the shared-library forms (including a
// library loaded and unloaded at run time with dlopen/dlclose) can be released and unloaded cleanly.
#ifndef NUMKIT_DETAIL_HPP
#define NUMKIT_DETAIL_HPP

#include <memory>
#include <mutex>
#include <unordered_map>

#include <sys/syscall.h>
#include <unistd.h>

#include "state.hpp"

namespace numkit::detail {

// OS thread id of the calling thread. It is unique among live threads and is the same id the diagnostics
// layer (support/probe.h) attaches to its events.
inline long tid() { return (long)syscall(SYS_gettid); }

// Everything the library holds. Guarded by one mutex, so the table is created at most once and every
// state is released exactly once, whether by its thread's exit, by shutdown(), or at process
// termination.
struct Store {
  std::mutex mtx;
  std::unique_ptr<Table> table;  // the single global table (at most one)
  std::unordered_map<long, std::unique_ptr<State>> states;  // one per using thread, keyed by thread id

  // Creates the table if needed and returns it. At most one table exists at any time.
  Table& table_or_create() {
    if (!table) table = std::make_unique<Table>();
    return *table;
  }

  // Returns the state owned by thread id, creating it on first use in that thread.
  State& state_or_create(long id) {
    auto it = states.find(id);
    if (it == states.end()) it = states.emplace(id, std::make_unique<State>()).first;
    return *it->second;
  }

  // Releases the state owned by thread id if it is still stored here and is the object s. A no-op if it
  // was already released (by this thread or by shutdown()). Returns true if it released the state.
  bool release_state(long id, const State* s) {
    auto it = states.find(id);
    if (it != states.end() && it->second.get() == s) {
      states.erase(it);  // the unique_ptr destroys the state
      return true;
    }
    return false;
  }
};

// The one Store per program (or per loaded copy of the shared library). A function-local static: created
// on first use and destroyed at process termination (or when the shared library is unloaded), releasing
// anything not already released.
inline Store& store() {
  static Store s;
  return s;
}

// Releases the state owned by thread id if the library still holds it. Called by a per-thread guard and
// by shutdown(); the match on the state object makes it safe to call more than once.
inline void release_state(long id, const State* s) {
  auto& r = store();
  std::lock_guard<std::mutex> g(r.mtx);
  r.release_state(id, s);
}

// The shared global table, created on first use and read by all threads.
inline Table& table() {
  auto& r = store();
  std::lock_guard<std::mutex> g(r.mtx);
  return r.table_or_create();
}

// Releases everything the library holds: the global table and every per-thread state.
inline void release_all() {
  auto& r = store();
  std::lock_guard<std::mutex> g(r.mtx);
  r.states.clear();  // destroys every per-thread state
  r.table.reset();   // destroys the global table
}

// The calling thread's state, created on first use in this thread. A per-thread guard (constructed only
// in threads that use the library) releases the state when the thread exits, so the library holds no
// state for a thread that is gone.
inline State& state() {
  struct Guard {
    long id = 0;
    const State* s = nullptr;
    ~Guard() {
      if (s != nullptr) release_state(id, s);
    }
  };
  static thread_local Guard g;
  long id = tid();
  auto& r = store();
  std::lock_guard<std::mutex> glock(r.mtx);
  State& st = r.state_or_create(id);
  g.id = id;
  g.s = &st;
  return st;
}

}  // namespace numkit::detail

#endif
