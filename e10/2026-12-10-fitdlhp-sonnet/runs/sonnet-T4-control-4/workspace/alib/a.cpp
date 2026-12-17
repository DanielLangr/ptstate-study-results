// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with any threading model (OpenMP, std::thread, ...). The table of blib is shared: it is built
// when the first thread enters alib and released when the last thread leaves it, under a mutex, so at
// most one table exists at a time. Each thread owns a temporary array in the explicit-state interface of
// blib, so alib never touches blib's per-thread array, which programs may use directly themselves.
// Calls of a_init_thread() nest per thread; only the outermost pair counts.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
long table_users = 0;  // threads currently between a_init_thread() and a_finalize_thread()

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;

  void enter() {
    if (depth++ > 0) return;
    {
      std::lock_guard<std::mutex> lock(table_mutex);
      if (table_users++ == 0) b_table_init();
    }
    temp = b_temp_alloc();
  }

  void leave() {
    if (depth == 0) return;
    if (--depth > 0) return;
    b_temp_free(temp);
    temp = nullptr;
    std::lock_guard<std::mutex> lock(table_mutex);
    if (--table_users == 0) b_table_free();
  }

  // A thread that ends without a_finalize_thread() does not leak its array or keep the table alive.
  ~ThreadState() {
    if (depth > 0) {
      depth = 1;
      leave();
    }
  }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() { state.enter(); }

void a_finalize_thread() { state.leave(); }

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {}

}
