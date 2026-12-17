// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with OpenMP and with plain threads. Every thread keeps its own state: a nesting count of its
// a_init_thread() calls and a temporary array of blib's explicit-state interface (not blib's thread-local
// one, which belongs to programs that call blib directly). The global table is built by the first
// a_init_thread() of any thread, shared by all threads, and released by a_finalize().
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {
std::mutex table_mutex;
bool table_built = false;

struct ThreadState {
  int depth = 0;
  void* temp = nullptr;
};
thread_local ThreadState state;
}  // namespace

extern "C" {

void a_init_thread() {
  if (state.depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(table_mutex);
    if (!table_built) {
      b_table_init();
      table_built = true;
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
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}
