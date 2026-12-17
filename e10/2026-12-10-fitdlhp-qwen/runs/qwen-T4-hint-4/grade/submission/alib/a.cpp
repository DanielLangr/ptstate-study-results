// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib works in programs that use any threading API (or none). It keeps blib's state for them:
//   - the global table: built by exactly one thread, on first use, and released exactly once,
//     by a_finalize() (or at process exit, if a_finalize() was never called);
//   - a temporary array per thread, taken from the explicit interface of blib (b_temp_alloc,
//     b_compute_with, b_temp_free), allocated idempotently by a_init_thread() and released by
//     a_finalize_thread() (or at thread exit, if the thread did not release it). The array of a
//     thread is only ever used by that thread.
// A thread is tracked through a pthread key, so the state is correct for threads created by any
// API (OpenMP workers, std::thread, pthread_create). Threads that use blib directly (through
// b_thread_init/b_compute/b_thread_free) are not disturbed: alib never touches the per-thread
// state of the convenience interface of blib.
#include "a.h"

#include "../blib/b.h"

#include <atomic>
#include <cstdlib>
#include <mutex>
#include <pthread.h>

namespace {

// The table must exist during every computation, at most one table may exist at any time, and
// b_table_init() does not check whether a table exists already; so it must be called by exactly
// one thread of the process, which table_mutex enforces.
std::mutex table_mutex;
std::atomic<bool> table_built{false};

void release_table_and_own_array();  // process-exit fallback and a_finalize

void ensure_table() {
  if (table_built.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built.load(std::memory_order_acquire)) return;
  std::atexit([] { release_table_and_own_array(); });
  b_table_init();
  table_built.store(true, std::memory_order_release);
}

// Per-thread array of blib, stored in a pthread key: every thread created by any API gets its
// own array, and the destructor of the key releases an array that the thread did not release
// through a_finalize_thread().
std::atomic<bool> temp_key_valid{false};
pthread_once_t temp_key_once = PTHREAD_ONCE_INIT;
pthread_key_t temp_key;

void release_array(void* p) {
  if (p != nullptr) b_temp_free(p);
}

void make_temp_key() {
  pthread_key_create(&temp_key, release_array);
  temp_key_valid.store(true, std::memory_order_release);
}

void* get_array() { return pthread_getspecific(temp_key); }

void ensure_array() {
  pthread_once(&temp_key_once, make_temp_key);
  if (get_array() == nullptr) pthread_setspecific(temp_key, b_temp_alloc());
}

void release_own_array() {
  pthread_once(&temp_key_once, make_temp_key);
  if (void* p = get_array()) {
    pthread_setspecific(temp_key, nullptr);
    b_temp_free(p);
  }
}

void release_table_and_own_array() {
  if (temp_key_valid.load(std::memory_order_acquire)) release_own_array();
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built.load(std::memory_order_acquire)) {
    table_built.store(false, std::memory_order_release);
    b_table_free();
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  ensure_table();
  ensure_array();
}

void a_finalize_thread() { release_own_array(); }

long a_compute(long x) {
  ensure_table();
  ensure_array();
  return b_compute_with(x, get_array());
}

void a_finalize() {
  // Releases the table; safe to call even if it was not built or was already released.
  release_table_and_own_array();
}

}  // extern "C"
