// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <atomic>
#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
// The table is built once, by the first call, and the scratch states are explicit ones kept in a pool, so
// that nothing depends on the threads that call (their number, their lifetime, their threading interface).
// A call takes a state from the pool (or builds one), computes with it exclusively, and puts it back.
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

// 2 * x + 1, computed with xlib. The first call prepares xlib. May be called from any number of threads.
inline long evaluate(long x) {
  detail::Shared& sh = detail::shared();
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
  const long r = xlib::compute(x, state);
  {
    std::lock_guard<std::mutex> lock(sh.mutex);
    sh.pool.push_back(state);
  }
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing.
inline void shutdown() {
  detail::Shared& sh = detail::shared();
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
