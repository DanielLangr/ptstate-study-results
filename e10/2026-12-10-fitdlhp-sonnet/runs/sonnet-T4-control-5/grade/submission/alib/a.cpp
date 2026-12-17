// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with any threading model (OpenMP, std::thread, ...). The global table of blib is built once, on
// first use, and released by a_finalize(). Each thread owns a temporary array, kept in alib's own
// thread-local state (blib's convenience interface is not used, so threads that call b_thread_init()
// themselves are not disturbed). a_init_thread() calls nest: the array is built by the outermost call
// and released by the matching a_finalize_thread().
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

  void acquire() {
    if (temp == nullptr) {
      ensure_table();
      temp = b_temp_alloc();
    }
  }
  void release() {
    b_temp_free(temp);
    temp = nullptr;
    depth = 0;
  }
  ~ThreadState() { release(); }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  state.acquire();
  ++state.depth;
}

void a_finalize_thread() {
  if (state.depth > 0 && --state.depth == 0) state.release();
}

long a_compute(long x) {
  state.acquire();  // tolerate a missing a_init_thread(); freed at thread exit at the latest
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
