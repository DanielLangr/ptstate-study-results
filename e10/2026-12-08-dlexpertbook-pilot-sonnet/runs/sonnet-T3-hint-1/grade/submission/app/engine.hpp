// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// Every thread that uses the layer holds one scratch state (xlib's own thread-local one) and one reference on
// the global table. The table exists while at least one thread holds a reference. A thread acquires them in
// host_thread_begin() (or lazily in evaluate()) and releases them in host_thread_end(); a thread_local guard
// releases them if the thread ends without that call, whatever API created the thread.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

struct Shared {
  std::mutex mutex;
  long users = 0;
};

// Intentionally leaked: threads may end after static destruction has begun.
inline Shared& shared() {
  static Shared* s = new Shared;
  return *s;
}

struct Local {
  bool active = false;

  void acquire() {
    if (active) return;
    {
      std::lock_guard<std::mutex> lock(shared().mutex);
      if (shared().users++ == 0) xlib::fill_tables();
    }
    xlib::thread_init();
    active = true;
  }

  void release() {
    if (!active) return;
    active = false;
    xlib::thread_fini();
    std::lock_guard<std::mutex> lock(shared().mutex);
    if (--shared().users == 0) xlib::free_tables();
  }

  ~Local() { release(); }
};

inline Local& local() {
  static thread_local Local l;
  return l;
}

}  // namespace detail

inline void host_thread_begin() { detail::local().acquire(); }

inline void host_thread_end() { detail::local().release(); }

// Nothing is left to release here: the table and the states go away with the threads that hold them.
inline void host_main_end() {}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  detail::Local& l = detail::local();
  l.acquire();
  return xlib::compute(x);
}

}  // namespace engine

#endif
