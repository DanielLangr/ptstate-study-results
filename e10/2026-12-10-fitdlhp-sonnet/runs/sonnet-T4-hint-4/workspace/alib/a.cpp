// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The table of blib is shared by all threads: it is built by the first thread that needs it and released
// by a_finalize(). Each thread has its own temporary array, built with the explicit-state interface of
// blib, so that the thread-local array of the convenience interface, which programs may use directly,
// is never touched. The per-thread state is a C++ thread_local, which works for threads of any API
// (OpenMP, std::thread, pthreads); an array of a thread that ends without a_finalize_thread() is released
// when the thread exits. a_init_thread() calls nest.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
bool table_built = false;

void ensure_table() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (!table_built) {
    b_table_init();
    table_built = true;
  }
}

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;
  void release() {
    if (temp != nullptr) b_temp_free(temp);
    temp = nullptr;
    depth = 0;
  }
  ~ThreadState() { release(); }
};
thread_local ThreadState state;

void ensure_temp() {
  if (state.temp == nullptr) {
    ensure_table();
    state.temp = b_temp_alloc();
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  ensure_temp();
  ++state.depth;
}

void a_finalize_thread() {
  if (state.depth > 0 && --state.depth == 0) state.release();
}

long a_compute(long x) {
  ensure_temp();
  return b_compute_with(x, state.temp);
}

void a_finalize() {
  state.release();
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}
