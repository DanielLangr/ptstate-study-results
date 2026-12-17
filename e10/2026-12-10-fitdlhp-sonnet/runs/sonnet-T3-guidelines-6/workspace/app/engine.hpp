// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any thread, of any origin. Each calling thread gets its own xlib state
// (explicit-state interface) at its first call; the global table is built by the first caller. The states
// are kept in a never-destroyed registry and are released at thread exit or by shutdown(), whichever
// comes first. shutdown() must be called when no other thread is inside evaluate(); it is optional
// for memory, and the computing layer can be used again afterwards.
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

// Releases the state of an exiting thread, unless shutdown() released it already.
struct Owner {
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
    if (!r.table_ready) {  // once, by whichever thread comes first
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

// Releases what the computing layer holds in xlib. Precondition: no other thread is inside evaluate().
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
