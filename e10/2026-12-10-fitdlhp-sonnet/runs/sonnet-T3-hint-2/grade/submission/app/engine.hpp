// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

// Thread-safe and independent of the threading API: no per-thread storage is used. The table is built once,
// and scratch states (explicit-state interface of xlib) are kept in a pool; a call holds one state for its
// duration, so a state is never used by two threads at once, and threads that come and go leak nothing.
namespace detail {
struct Shared {
  std::mutex mutex;
  bool started = false;
  std::vector<xlib::State*> pool;
};
inline Shared& shared() {
  static Shared s;
  return s;
}
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  auto& sh = detail::shared();
  xlib::State* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(sh.mutex);
    if (!sh.started) {
      xlib::fill_tables();
      sh.started = true;
    }
    if (!sh.pool.empty()) {
      state = sh.pool.back();
      sh.pool.pop_back();
    }
  }
  if (state == nullptr) state = xlib::temp_alloc();
  const long result = xlib::compute(x, state);
  {
    std::lock_guard<std::mutex> lock(sh.mutex);
    sh.pool.push_back(state);
  }
  return result;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  auto& sh = detail::shared();
  std::lock_guard<std::mutex> lock(sh.mutex);
  for (xlib::State* s : sh.pool) xlib::temp_free(s);
  sh.pool.clear();
  if (sh.started) {
    xlib::free_tables();
    sh.started = false;
  }
}

}  // namespace engine

#endif
