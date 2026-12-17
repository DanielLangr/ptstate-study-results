// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with OpenMP and with plain threads; it does not use OpenMP constructs.
//  - The global table of blib is built by the first a_init_thread() (of any thread) and released by
//    a_finalize(); a mutex guards it, so there is never more than one table, and it exists while any
//    thread may compute (also threads that use blib directly next to alib).
//  - Each thread has its own temporary array, made with the explicit-state interface of blib, so alib
//    never touches the thread-local array of blib's convenience interface that programs may use. Calls
//    of a_init_thread() nest per thread: the array is built by the outermost one and released by the
//    matching a_finalize_thread().
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
bool table_exists = false;

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;
  ~ThreadState() {  // thread ended without a_finalize_thread()
    if (temp != nullptr) b_temp_free(temp);
  }
};
thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  if (state.depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(table_mutex);
    if (!table_exists) {
      b_table_init();
      table_exists = true;
    }
  }
  state.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (state.depth == 0 || --state.depth > 0) return;
  b_temp_free(state.temp);
  state.temp = nullptr;
}

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_exists) {
    b_table_free();
    table_exists = false;
  }
}

}
