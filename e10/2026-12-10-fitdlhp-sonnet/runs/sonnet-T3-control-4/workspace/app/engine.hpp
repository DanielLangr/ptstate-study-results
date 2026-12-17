// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() from any number of threads (of any threading interface) and, at the end of
// main when no thread is computing, shutdown(); see README.md.
//
// Scratch states are not tied to threads (no thread_init()/thread_fini()): they come from a pool, so that
// it does not matter which threads call, how they were created, or when they end.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Slot {
  xlib::State* state;
  Slot* next;
};

// Plain objects without destructors, so that they are usable at any time of process exit.
inline std::mutex lock;
inline bool started = false;  // the table exists
inline Slot* free_slots = nullptr;

inline Slot* acquire() {
  std::lock_guard<std::mutex> g(lock);
  if (!started) {
    xlib::fill_tables();
    started = true;
  }
  if (Slot* s = free_slots) {
    free_slots = s->next;
    return s;
  }
  return new Slot{xlib::temp_alloc(), nullptr};
}

inline void release(Slot* s) {
  std::lock_guard<std::mutex> g(lock);
  s->next = free_slots;
  free_slots = s;
}

}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib. Thread-safe.
inline long evaluate(long x) {
  detail::Slot* s = detail::acquire();
  long r = xlib::compute(x, s->state);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  std::lock_guard<std::mutex> g(detail::lock);
  while (detail::Slot* s = detail::free_slots) {
    detail::free_slots = s->next;
    xlib::temp_free(s->state);
    delete s;
  }
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
