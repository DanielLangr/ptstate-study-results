// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any thread and, at the end of main, shutdown(); see README.md.
//
// xlib's convenience interface needs thread_init()/thread_fini() in every calling thread, which a front end
// with unknown threading cannot provide. The layer therefore uses the explicit-state interface: each calling
// thread gets a state on first use (kept in a registry, released at thread exit or by shutdown()), and the
// global table is built once, by whichever thread comes first.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

inline std::atomic<long> generation{0};  // incremented by shutdown(); invalidates all states
inline std::atomic<bool> table_ready{false};

struct Registry {  // never destroyed (static destruction may run while threads still exit)
  std::mutex m;
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {  // trivial type: constant initialization
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of a finished thread, unless shutdown() has released it already. Only an optimization:
// nothing depends on it, since shutdown() releases every state.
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
    if (!table_ready.load(std::memory_order_relaxed)) {
      xlib::fill_tables();
      table_ready.store(true, std::memory_order_release);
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
// Optional for memory, but a front end calls it once, at the end of main. evaluate() may be used afterwards.
inline void shutdown() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (xlib::State* s : r.states) xlib::temp_free(s);
  r.states.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
  if (detail::table_ready.exchange(false, std::memory_order_acq_rel)) xlib::free_tables();
}

}  // namespace engine

#endif
