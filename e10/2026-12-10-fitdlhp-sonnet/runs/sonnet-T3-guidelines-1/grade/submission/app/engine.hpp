// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any thread and, at the end of main, shutdown(); see README.md.
//
// It works over the explicit-state interface of xlib: each calling thread gets a state at its first
// call, kept in a registry. States are released when their thread ends and, at the latest, by
// shutdown(). The global table is built by the first call and released by shutdown().
// shutdown() requires that no other thread is inside evaluate(); afterwards the layer can be used again.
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

// Releases the state of an exiting thread early. Nothing depends on it: shutdown() releases the rest.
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

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main,
// when no other thread is computing.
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
