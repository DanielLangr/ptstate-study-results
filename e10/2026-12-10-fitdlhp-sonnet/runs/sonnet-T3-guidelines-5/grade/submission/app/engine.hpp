// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any number of threads, of any origin. No thread-local storage and no
// thread-exit hook is used: states of xlib (explicit-state interface) are kept in a pool, taken for one
// call and given back. The table of xlib is built by the first call and released by shutdown().
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Pool {
  std::mutex m;
  std::vector<xlib::State*> idle;
  bool table = false;
};

// Never destroyed: nothing is released during static destruction.
inline Pool& pool() {
  static Pool* p = new Pool;
  return *p;
}

inline xlib::State* acquire() {
  Pool& p = pool();
  {
    std::lock_guard<std::mutex> lock(p.m);
    if (!p.table) {
      xlib::fill_tables();
      p.table = true;
    }
    if (!p.idle.empty()) {
      xlib::State* s = p.idle.back();
      p.idle.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();
}

inline void release(xlib::State* s) {
  Pool& p = pool();
  std::lock_guard<std::mutex> lock(p.m);
  p.idle.push_back(s);
}

}  // namespace detail

// 2 * x + 1, computed with xlib. Callable from any thread.
inline long evaluate(long x) {
  xlib::State* s = detail::acquire();
  long r = xlib::compute(x, s);
  detail::release(s);
  return r;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main, when no
// other thread is computing. Computing is possible again afterwards.
inline void shutdown() {
  detail::Pool& p = detail::pool();
  std::lock_guard<std::mutex> lock(p.m);
  for (xlib::State* s : p.idle) xlib::temp_free(s);
  p.idle.clear();
  if (p.table) {
    xlib::free_tables();
    p.table = false;
  }
}

}  // namespace engine

#endif
