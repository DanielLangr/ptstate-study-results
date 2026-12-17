// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Threads may come from any threading API, so no OpenMP constructs are used. Each thread keeps its own
// state (a nesting depth of a_init_thread() calls and a temporary array of blib's explicit-state
// interface, so that it does not interfere with programs that use blib's convenience interface
// directly). The single global table of blib is built by the first thread that initializes alib and
// released by a_finalize().
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex& table_mutex() {
  static std::mutex* m = new std::mutex;  // never destroyed: threads may end after static destruction
  return *m;
}
bool table_exists = false;  // guarded by table_mutex()

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;

  void acquire() {
    if (depth++ > 0) return;
    {
      std::lock_guard<std::mutex> lock(table_mutex());
      if (!table_exists) {
        b_table_init();
        table_exists = true;
      }
    }
    temp = b_temp_alloc();
  }
  void release() {
    if (depth == 0) return;
    if (--depth > 0) return;
    b_temp_free(temp);
    temp = nullptr;
  }
  ~ThreadState() {  // a thread that ends without a_finalize_thread()
    depth = depth > 0 ? 1 : 0;
    release();
  }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() { state.acquire(); }

void a_finalize_thread() { state.release(); }

long a_compute(long x) {
  if (state.depth == 0) state.acquire();  // not initialized: released by a_finalize_thread() or thread end
  return b_compute_with(x, state.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex());
  if (table_exists) b_table_free();
  table_exists = false;
}

}
