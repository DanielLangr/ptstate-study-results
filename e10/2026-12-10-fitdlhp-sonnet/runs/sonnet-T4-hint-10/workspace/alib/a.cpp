// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The global table of blib is built by the first a_init_thread() of any thread and released by
// a_finalize(), under a mutex, so it exists exactly once while alib is in use, whatever threading API
// the host uses. Per-thread state is a counter and a temporary array in the explicit-state interface of
// blib; it never touches blib's own thread-local array, so programs that call b_thread_init() and
// friends themselves are not disturbed. The state is trivially destructible and needs no dynamic TLS
// registration, so it works in threads created by any API.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {
std::mutex table_mutex;
bool table_built = false;

struct ThreadState {
  int depth;
  void* temp;
};
thread_local ThreadState state = {0, nullptr};
}  // namespace

extern "C" {

void a_init_thread() {
  {
    std::lock_guard<std::mutex> lock(table_mutex);
    if (!table_built) {
      b_table_init();
      table_built = true;
    }
  }
  if (state.depth++ == 0) state.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (state.depth == 0) return;
  if (--state.depth == 0) {
    b_temp_free(state.temp);
    state.temp = nullptr;
  }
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
