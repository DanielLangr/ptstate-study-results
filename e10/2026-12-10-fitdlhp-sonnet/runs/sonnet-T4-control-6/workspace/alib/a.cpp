// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with any threading: OpenMP, std::thread, or others. Every thread keeps a nesting count of its
// a_init_thread() calls and its own temporary array (explicit-state interface of blib, so that the
// array of blib's convenience interface, which programs may use directly, is never touched). The
// global table is reference-counted over the threads that currently hold an array, under a mutex:
// built by the first thread to initialize, released by the last to finalize.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
long table_users = 0;

void table_acquire() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_users++ == 0) b_table_init();
}

void table_release() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (--table_users == 0) b_table_free();
}

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;

  void release() {
    if (temp != nullptr) {
      b_temp_free(temp);
      temp = nullptr;
      table_release();
    }
    depth = 0;
  }
  ~ThreadState() { release(); }  // thread ended without a_finalize_thread()
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  if (state.depth++ > 0) return;
  table_acquire();
  state.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (state.depth == 0) return;
  if (--state.depth == 0) state.release();
}

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {}

}
