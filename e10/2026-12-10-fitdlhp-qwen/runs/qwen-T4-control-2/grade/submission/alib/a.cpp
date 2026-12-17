// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Design notes
//
// The global table. blib's b_table_init() does not check whether a table exists already and
// b_table_free() releases whatever table exists, so alib is the only place of the program that
// calls them. The table is built exactly once, by the first thread that needs it, and released
// exactly once, when the program is ending (a_finalize(), with a fallback when the process
// ends). While it is alive it exists during every computation, and at most one table exists at
// any time.
//
// The temporary arrays. alib keeps its own array per thread through blib's explicit-state
// interface (b_temp_alloc/b_temp_free/b_compute_with). It deliberately does not use blib's
// per-thread convenience state (b_thread_init/b_thread_free/b_compute): that state is shared
// with programs that use blib directly, and b_thread_init() is not idempotent, so writing to
// it would break (or be broken by) such programs.
//
// a_init_thread() is idempotent while the array is alive, and a_finalize_thread() releases it
// exactly when the last init of the thread is balanced. A thread that exits without a final
// a_finalize_thread() still gets its array released, by the destructor of alib's per-thread
// state.
//
// No OpenMP constructs are used: the synchronization is std::atomic and std::mutex, so alib
// works in programs parallelized with OpenMP as well as in programs that use std::thread.
#include "a.h"

#include <atomic>
#include <cstdlib>
#include <mutex>

#include "../blib/b.h"

namespace {

// alib's per-thread state: the thread's temporary array of blib. The destructor reclaims the
// array of a thread that exits without a final a_finalize_thread(), so the array is not leaked
// and the table it was keeping alive is released by the last user, as documented.
struct PerThread {
  void* temp = nullptr;
  ~PerThread() {
    if (temp != nullptr) {
      b_temp_free(temp);
      temp = nullptr;
    }
  }
};
thread_local PerThread pt;

// State of the blib table: ready means the table was built and not yet released. table_mutex
// serializes the (rare) transitions; table_ready gives the common case a lock-free check.
std::atomic<bool> table_ready{false};
std::mutex table_mutex;

void ensure_table() {
  if (table_ready.load(std::memory_order_relaxed)) return;
  std::lock_guard<std::mutex> lock(table_mutex);
  if (!table_ready.load(std::memory_order_relaxed)) {
    b_table_init();
    table_ready.store(true, std::memory_order_relaxed);
  }
}

void release_table() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_ready.load(std::memory_order_relaxed)) {
    b_table_free();
    table_ready.store(false, std::memory_order_relaxed);
  }
}

// Fallback release when the process ends, in case a_finalize() was never called. It is
// registered at the first use of alib, i.e. after the load-time registrations, so it runs
// before them, and thus before the end-of-process diagnostics.
void register_fallback_once() {
  static std::atomic<bool> registered{false};
  bool want = false;
  if (registered.compare_exchange_strong(want, true))
    std::atexit(release_table);
}

}  // namespace

extern "C" {

void a_init_thread() {
  if (pt.temp == nullptr)
    pt.temp = b_temp_alloc();
  register_fallback_once();
  ensure_table();
}

void a_finalize_thread() {
  if (pt.temp != nullptr) {
    b_temp_free(pt.temp);
    pt.temp = nullptr;
  }
}

long a_compute(long x) {
  if (pt.temp == nullptr) {  // a_init_thread() is expected first; tolerate its absence
    pt.temp = b_temp_alloc();
    register_fallback_once();
  }
  ensure_table();
  return b_compute_with(x, pt.temp);
}

void a_finalize() { release_table(); }

}
