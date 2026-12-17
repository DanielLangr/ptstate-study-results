// The computing layer of the program: the only code that uses xlib (third_party/xlib/xlib.hpp).
// Front ends call evaluate() and the three functions below; see README.md, "Calls made by front ends".
//
// The layer works no matter which thread (of any origin) calls it, and from many such threads at the same
// time: the main thread, the threads and tasks of OpenMP (any runtime), std::thread, std::async, POSIX
// threads, the tasks of oneTBB, and the parallel algorithms of the C++ standard library.
//
//   * The global table of xlib is built on first use by exactly one thread; at most one table exists at
//     any time; it is released by host_main_end().
//   * Every thread that uses the layer holds at most one scratch state, kept in thread-local storage. The
//     state is built once when a use begins and reused for every evaluate() of that use. It is released
//     when the use ends (host_thread_end()) and, as a safety net, when the thread ends without having
//     released it.
//
// Only the C++ standard library and POSIX are used, so the layer behaves the same under GCC, Clang and the
// Intel compiler, and under any OpenMP runtime.
#ifndef APP_ENGINE_HPP
#define APP_ENGINE_HPP

#include <mutex>
#include <pthread.h>

#include "xlib/xlib.hpp"

namespace engine {

namespace detail {

// The global table: at most one, built on first need, released by host_main_end().
//
// xlib::fill_tables() overwrites the current table without releasing it, so it must be called only when no
// table exists; a mutex and a flag enforce that from any number of threads.
inline std::mutex& table_guard() {
  static std::mutex m;
  return m;
}
inline bool& table_present() {
  static bool v = false;
  return v;
}
inline void ensure_table() {
  std::lock_guard<std::mutex> lk(table_guard());
  if (!table_present()) {
    xlib::fill_tables();
    table_present() = true;
  }
}
inline void release_table() {
  std::lock_guard<std::mutex> lk(table_guard());
  if (table_present()) {
    xlib::free_tables();
    table_present() = false;
  }
}

// The scratch state of the calling thread (nullptr when the thread has none), kept in thread-local
// storage. xlib::compute(x, state) takes the state explicitly, so a state is built once and reused for
// every evaluate() of the thread's current use.
inline xlib::State*& scratch() {
  static thread_local xlib::State* p = nullptr;
  return p;
}

// A permanent, non-null object whose address is stored with the thread key below; the value is never
// dereferenced, it only arms the key's destructor for the calling thread.
inline void* marker() {
  static int m = 1;
  return &m;
}
inline void free_scratch(void* value) {
  (void)value;
  xlib::State* s = scratch();
  if (s != nullptr) {
    xlib::temp_free(s);
    scratch() = nullptr;
  }
}
inline pthread_key_t make_scratch_key() {
  pthread_key_t key;
  pthread_key_create(&key, &free_scratch);
  return key;
}
// A POSIX thread key whose destructor releases the scratch state of a thread when it ends. When a value is
// stored under it, the runtime runs the destructor in that thread when the thread exits -- which the front
// ends cannot always guarantee (host_thread_end() is not always the last act of a thread) -- so no state
// outlives its thread. The state is never shared, so the destructor sees no concurrent access.
inline pthread_key_t& scratch_key() {
  static pthread_key_t k = make_scratch_key();
  return k;
}

}  // namespace detail

// Enter the computing layer from the calling thread (main, an OpenMP thread, a created thread, or the
// start of a task of a runtime whose threads are not under the front end's control). Build the global
// table if it is not there, and give the thread a scratch state if it does not have one yet.
inline void host_thread_begin() {
  detail::ensure_table();
  if (detail::scratch() == nullptr) {
    detail::scratch() = xlib::temp_alloc();
    // Arm the thread-key destructor so the state is released if this thread ends without host_thread_end().
    pthread_setspecific(detail::scratch_key(), detail::marker());
  }
}

// Leave the computing layer from the calling thread: release the thread's scratch state (a later
// host_thread_begin() of the same thread builds a new one).
inline void host_thread_end() { detail::free_scratch(nullptr); }

// Called once by the main thread at the end of main: release the global table. The layer may still be used
// afterwards; the next host_thread_begin() rebuilds the table.
inline void host_main_end() { detail::release_table(); }

// 2 * x + 1, computed with xlib in the scratch state of the calling thread.
inline long evaluate(long x) { return xlib::compute(x, detail::scratch()); }

}  // namespace engine

#endif
