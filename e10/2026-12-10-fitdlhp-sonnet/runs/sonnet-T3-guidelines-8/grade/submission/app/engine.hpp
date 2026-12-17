// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any thread and, at the end of main, shutdown(); see README.md.
//
// It is an adapter over the explicit-state interface of xlib: every thread that calls evaluate() gets a
// state of its own at its first call; the layer is the only code that creates or releases xlib states and
// the table. Nothing depends on thread exit: a state is released by shutdown() or, as a courtesy, when
// its thread ends.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

inline std::atomic<long> generation{0};
inline std::atomic<bool> table_ready{false};

struct Registry {  // never destroyed
  std::mutex m;
  std::unordered_set<xlib::State*> states;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {  // trivial: constant initialization, no destructor
  xlib::State* state;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the state of an ending thread, unless shutdown() released it already.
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
    if (!table_ready.load(std::memory_order_relaxed)) {  // once, by whichever thread comes first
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

// 2 * x + 1, computed with xlib. Callable from any thread; the first call prepares xlib.
inline long evaluate(long x) { return xlib::compute(x, detail::own_state()); }

// Releases what the computing layer holds in xlib. Call it when no other thread is computing; evaluate()
// can be used again afterwards.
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
