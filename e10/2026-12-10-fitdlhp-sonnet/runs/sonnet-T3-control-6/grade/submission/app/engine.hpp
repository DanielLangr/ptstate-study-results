// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and, at the end of main, shutdown(); see README.md.
//
// evaluate() may be called from any number of threads, whatever threading interface creates them. It does not
// rely on per-thread state of xlib (whose lifetime would depend on the threads): it takes a scratch state from
// a shared pool for the duration of one computation and returns it. The table is built by the first call.
// shutdown() releases the states and the table; no other thread may be computing then.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {
inline std::mutex mutex;
inline bool started = false;
inline std::vector<xlib::State*> idle;  // states not in use
}  // namespace detail

// 2 * x + 1, computed with xlib. The first call prepares xlib.
inline long evaluate(long x) {
  xlib::State* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(detail::mutex);
    if (!detail::started) {
      xlib::fill_tables();
      detail::started = true;
    }
    if (!detail::idle.empty()) {
      state = detail::idle.back();
      detail::idle.pop_back();
    }
  }
  if (state == nullptr) state = xlib::temp_alloc();

  const long result = xlib::compute(x, state);

  std::lock_guard<std::mutex> lock(detail::mutex);
  detail::idle.push_back(state);
  return result;
}

// Releases what the computing layer holds in xlib. A front end calls it once, at the end of main.
inline void shutdown() {
  std::lock_guard<std::mutex> lock(detail::mutex);
  for (xlib::State* s : detail::idle) xlib::temp_free(s);
  detail::idle.clear();
  detail::idle.shrink_to_fit();
  if (detail::started) {
    xlib::free_tables();
    detail::started = false;
  }
}

}  // namespace engine

#endif
