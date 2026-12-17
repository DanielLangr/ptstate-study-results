// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib is used from OpenMP programs and from programs with plain threads (std::thread), and next to
// direct use of blib's per-thread interface. It therefore must not rely on OpenMP for its own
// synchronization, and it must not share state with the caller's own blib use.
//
// Global table: blib allows at most one table at any time, the table must exist during every
// computation, and b_table_init() does not check for an existing table. alib therefore builds the
// table exactly once, on the first a_init_thread() (or a_compute()), keeps it alive while threads
// use alib, and releases it in a_finalize() (or at process end, as a backstop). Repeated
// a_init_thread() calls find the table already built, in OpenMP regions as in plain threads.
//
// Temporary arrays: alib keeps each thread's array in its own thread-local storage and uses blib's
// explicit interface (b_temp_alloc/b_temp_free/b_compute_with), not the convenience
// b_thread_init/b_thread_free. Those share one per-thread slot inside blib, so they would clobber
// the arrays of a program that also uses blib directly, and b_thread_init() is not idempotent.
#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <cstdlib>
#include <mutex>

namespace {
struct Thread {
  void* temp = nullptr;  // the blib array of this thread; nullptr while the thread does not use alib
  ~Thread() {  // the thread ended without a_finalize_thread(): release its array
    if (temp != nullptr) b_temp_free(temp);
  }
};
thread_local Thread tls_thread;

std::mutex g_table_mutex;     // guards g_table_exists and the calls of b_table_init()/b_table_free()
std::atomic<bool> g_table_exists{false};

// Makes sure the global table of blib exists; safe to call from any number of threads.
void ensure_table() {
  if (g_table_exists.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_table_mutex);
  if (!g_table_exists.load(std::memory_order_relaxed)) {
    b_table_init();  // exactly one thread builds the table, and no later call builds another one
    g_table_exists.store(true, std::memory_order_release);
  }
}

// Makes sure the calling thread can compute: the table exists and the thread has its own array.
void ensure_thread() {
  ensure_table();
  if (tls_thread.temp == nullptr) tls_thread.temp = b_temp_alloc();
}

// Releases the global table if it still exists; safe to call more than once and from any thread.
void free_table() {
  std::lock_guard<std::mutex> lock(g_table_mutex);
  if (g_table_exists.load(std::memory_order_relaxed)) {
    b_table_free();
    g_table_exists.store(false, std::memory_order_relaxed);
  }
}
void free_table_at_exit() { free_table(); }  // backstop for a program that did not call a_finalize()
struct RegisterExit {
  RegisterExit() { std::atexit(free_table_at_exit); }
};
RegisterExit g_register_exit;
}  // namespace

extern "C" {

void a_init_thread() { ensure_thread(); }

long a_compute(long x) {
  ensure_thread();
  return b_compute_with(x, tls_thread.temp);
}

void a_finalize_thread() {
  if (tls_thread.temp != nullptr) {
    b_temp_free(tls_thread.temp);
    tls_thread.temp = nullptr;
  }
}

void a_finalize() { free_table(); }

}
