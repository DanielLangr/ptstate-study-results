// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any thread, created with any threading API. It does not depend on the
// identity or lifetime of the calling thread: xlib's per-thread convenience interface is not used (its
// state would leak when a thread ends, or be missing in threads we do not control). Instead the layer
// keeps a pool of explicit xlib states; each call borrows one for its duration, so no state is ever used
// by two threads at once.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
struct Shared {
  std::mutex mutex;
  bool started = false;
  std::vector<xlib::State*> idle;
};
inline Shared& shared() {
  static Shared s;
  return s;
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  auto& s = detail::shared();
  xlib::State* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.started) {
      xlib::fill_tables();
      s.started = true;
    }
    if (!s.idle.empty()) {
      state = s.idle.back();
      s.idle.pop_back();
    }
  }
  if (state == nullptr) state = xlib::temp_alloc();  // expensive: done outside the lock
  const long r = xlib::compute(x, state);
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.idle.push_back(state);
  }
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  auto& s = detail::shared();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (s.started) {
    for (xlib::State* st : s.idle) xlib::temp_free(st);
    s.idle.clear();
    xlib::free_tables();
    s.started = false;
  }
}

}  // namespace engine

#endif
