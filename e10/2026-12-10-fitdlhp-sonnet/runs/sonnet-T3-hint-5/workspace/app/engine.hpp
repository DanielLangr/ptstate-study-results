// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any thread, whatever API created it. The global table is built once, by
// the first call. Each thread uses its own xlib state (explicit-state interface), kept in a thread_local
// cache; states of exited threads go back to a pool and are reused. shutdown() releases every state and
// the table; it must be called when no other thread is computing. A later evaluate() starts afresh.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Registry {
  std::mutex mutex;
  bool table_built = false;
  std::atomic<unsigned long> generation{1};  // changes at every shutdown(); written under mutex
  std::vector<xlib::State*> all;          // every state that exists
  std::vector<xlib::State*> idle;         // states not owned by a live thread
};

// Never destroyed, so that threads ending late can still reach it.
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Per-thread cache of the thread's state; returns it to the pool when the thread ends.
struct Local {
  xlib::State* state = nullptr;
  unsigned long generation = 0;
  ~Local() {
    if (!state) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (generation == r.generation) r.idle.push_back(state);  // else shutdown() already freed it
  }
};

inline thread_local Local local;

inline xlib::State* acquire(Local& l) {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  if (!r.table_built) {
    xlib::fill_tables();
    r.table_built = true;
  }
  xlib::State* s;
  if (!r.idle.empty()) {
    s = r.idle.back();
    r.idle.pop_back();
  } else {
    s = xlib::temp_alloc();
    r.all.push_back(s);
  }
  l.state = s;
  l.generation = r.generation;
  return s;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  detail::Local& l = detail::local;
  xlib::State* s = l.state;
  if (s && l.generation != detail::registry().generation.load(std::memory_order_acquire)) s = nullptr;
  if (!s) s = detail::acquire(l);
  return xlib::compute(x, s);
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (xlib::State* s : r.all) xlib::temp_free(s);
  r.all.clear();
  r.idle.clear();
  if (r.table_built) {
    xlib::free_tables();
    r.table_built = false;
  }
  ++r.generation;
}

}  // namespace engine

#endif
