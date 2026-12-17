// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any thread and, at the end of main, shutdown(); see README.md.
//
// xlib's per-thread convenience interface is not used: each thread owns a state built with the explicit-state
// interface, created at its first evaluate(). States are registered, so shutdown() releases all of them (also
// those of threads that are still running); a thread that ends releases its own state as well. The table is
// built once, by the first thread that needs it.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Registry {  // never destroyed
  std::mutex m;
  std::unordered_set<xlib::State*> states;
  std::atomic<long> generation{0};
  bool table_ready = false;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of the ending thread, unless shutdown() released it already.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == r.generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      xlib::temp_free(slot.state);
    slot.state = nullptr;
  }
};

inline xlib::State* own_state() {
  Registry& r = registry();
  if (slot.state == nullptr || slot.gen != r.generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::lock_guard<std::mutex> lock(r.m);
    if (!r.table_ready) {
      xlib::fill_tables();
      r.table_ready = true;
    }
    xlib::State* s = xlib::temp_alloc();
    r.states.insert(s);
    slot = {s, r.generation.load(std::memory_order_relaxed)};
  }
  return slot.state;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Callable from any thread.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// Releases what the computing layer holds in xlib. Call it once, at the end of main, when no other thread is
// inside evaluate(). Evaluating again afterwards is possible.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  r.generation.fetch_add(1, std::memory_order_acq_rel);
  if (r.table_ready) {
    xlib::free_tables();
    r.table_ready = false;
  }
}

}  // namespace engine

#endif
