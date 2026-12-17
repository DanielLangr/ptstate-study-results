// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any number of threads and, at the end of main, shutdown(); see README.md.
//
// It uses the explicit-state interface of xlib (guideline P2). Each calling thread gets a state at its first
// call, kept in a registry; the global table is built by the first call. shutdown() releases all states and
// the table; it requires that no other thread is inside evaluate(), and evaluate() may be used again after it.
// Nothing depends on a thread-exit hook: it only releases a state earlier when a thread ends.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Registry {  // never destroyed (L5)
  std::mutex m;
  std::unordered_set<xlib::State*> states;
  bool table_ready = false;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<long> generation{0};

struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

struct Owner {  // releases the state early when the thread ends; correctness does not depend on it
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;
  }
};

inline xlib::State* own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (!r.table_ready) {
      xlib::fill_tables();
      r.table_ready = true;
    }
    xlib::State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Callable from any thread.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// Releases what the computing layer holds in xlib. Call it when no other thread is in evaluate().
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (r.table_ready) {
    xlib::free_tables();
    r.table_ready = false;
  }
}

}  // namespace engine

#endif
