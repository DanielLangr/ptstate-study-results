// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with any threading model (OpenMP, std::thread, ...). Each thread keeps a nesting count of its
// a_init_thread() calls and its own temporary array, built with blib's explicit-state interface so that
// the thread-local array of blib, which programs may use directly, is left alone. The global table is
// shared by all threads that are initialized: the first one builds it, the last one to finish releases it.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
long table_users = 0;  // threads currently initialized; guarded by table_mutex

struct ThreadState {
  int depth = 0;
  void* temp = nullptr;

  void init() {
    if (depth++ > 0) return;
    {
      std::lock_guard<std::mutex> lock(table_mutex);
      if (table_users++ == 0) b_table_init();
    }
    temp = b_temp_alloc();
  }

  void finalize() {
    if (depth == 0) return;
    if (--depth > 0) return;
    b_temp_free(temp);
    temp = nullptr;
    std::lock_guard<std::mutex> lock(table_mutex);
    if (--table_users == 0) b_table_free();
  }

  // A thread that ends without finalizing releases what it holds.
  ~ThreadState() {
    if (depth > 0) {
      depth = 1;
      finalize();
    }
  }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() { state.init(); }

void a_finalize_thread() { state.finalize(); }

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {}

}
