// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The table of blib is global: it is built by the first a_init_thread() of any thread (under a mutex, so
// that exactly one table exists) and released by a_finalize(). The temporary array of a thread is built
// with the explicit-state interface of blib and kept in a thread_local object of alib, so it does not
// depend on the threading API and does not touch the array of blib's convenience interface, which programs
// that use blib directly manage themselves. Calls of a_init_thread() nest; the array is released by the
// matching outermost a_finalize_thread(), or when the thread ends.
#include "a.h"

#include <mutex>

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
  int depth = 0;
  void* temp = nullptr;

  void acquire() {
    if (temp == nullptr) {
      ensure_table();
      temp = b_temp_alloc();
    }
  }
  void release() {
    b_temp_free(temp);
    temp = nullptr;
  }
  ~ThreadState() { release(); }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  ThreadState& s = state;
  ++s.depth;
  s.acquire();
}

void a_finalize_thread() {
  ThreadState& s = state;
  if (s.depth > 0) --s.depth;
  if (s.depth == 0) s.release();
}

long a_compute(long x) {
  ThreadState& s = state;
  s.acquire();  // tolerate a missing a_init_thread(); released at a_finalize_thread() or thread end
  return b_compute_with(x, s.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}
