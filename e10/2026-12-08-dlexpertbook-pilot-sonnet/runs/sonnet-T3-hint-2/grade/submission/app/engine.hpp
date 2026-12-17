// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// Scratch states use xlib's explicit-state interface, so that nothing depends on which thread built a state
// or on how a thread ends. Released states go to a pool and are reused by any thread; each thread caches the
// state it holds in a thread_local, which is given back at host_thread_end() or, as a safety net, when the
// thread exits. The pool and the table are released by host_main_end() and, as a safety net, at process exit.
// Everything is rebuilt lazily if the layer is used again afterwards.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <vector>

#include "xlib/xlib.hpp"

namespace engine {
namespace detail {

struct Shared {
  std::mutex mu;
  std::vector<xlib::State*> pool;  // idle states
  bool table_built = false;
  bool closed = false;  // process exit has released everything

  void ensure_table() {  // mu held
    if (!table_built || xlib::detail::table.load() == nullptr) {
      if (xlib::detail::table.load() == nullptr) xlib::fill_tables();
      table_built = true;
    }
  }
  void release_all() {  // mu held
    for (xlib::State* s : pool) xlib::temp_free(s);
    pool.clear();
    xlib::free_tables();
    table_built = false;
  }
};

// Never destroyed, so that late thread-exit destructors can still use it.
inline Shared& shared() {
  static Shared* s = new Shared;
  return *s;
}

struct ExitGuard {
  ~ExitGuard() {
    Shared& sh = shared();
    std::lock_guard<std::mutex> lk(sh.mu);
    sh.closed = true;
    sh.release_all();
  }
};
inline ExitGuard exit_guard;  // constructed with the first inclusion, destroyed at process exit

inline void give_back(xlib::State* s) {
  if (s == nullptr) return;
  Shared& sh = shared();
  std::lock_guard<std::mutex> lk(sh.mu);
  if (sh.closed)
    xlib::temp_free(s);
  else
    sh.pool.push_back(s);
}

struct Local {
  xlib::State* state = nullptr;
  ~Local() {
    give_back(state);
    state = nullptr;
  }
};
inline thread_local Local local;

inline xlib::State* acquire() {
  Shared& sh = shared();
  {
    std::lock_guard<std::mutex> lk(sh.mu);
    sh.ensure_table();
    if (!sh.pool.empty()) {
      xlib::State* s = sh.pool.back();
      sh.pool.pop_back();
      return s;
    }
  }
  return xlib::temp_alloc();  // expensive: outside the lock
}

}  // namespace detail

inline void host_thread_begin() {
  if (detail::local.state == nullptr) detail::local.state = detail::acquire();
}

inline void host_thread_end() {
  detail::give_back(detail::local.state);
  detail::local.state = nullptr;
}

inline void host_main_end() {
  detail::Shared& sh = detail::shared();
  std::lock_guard<std::mutex> lk(sh.mu);
  sh.release_all();
}

// 2 * x + 1, computed with xlib.
inline long evaluate(long x) {
  if (detail::local.state == nullptr || xlib::detail::table.load() == nullptr) {
    // Not begun (or the table was released by host_main_end()): build what is missing.
    if (detail::local.state == nullptr) detail::local.state = detail::acquire();
    else {
      std::lock_guard<std::mutex> lk(detail::shared().mu);
      detail::shared().ensure_table();
    }
  }
  return xlib::compute(x, detail::local.state);
}

}  // namespace engine

#endif
