// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Every thread that uses alib has its own temporary array of blib (explicit-state interface, so that it
// does not interfere with arrays that a program builds itself with b_thread_init()). a_init_thread() and
// a_finalize_thread() nest per thread. The table of blib is shared: it is built when the first thread
// initializes and released when the last one finalizes, guarded by a mutex. This works for OpenMP threads
// and for any other threads alike.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex mu;
long users = 0;  // threads that hold the table; guarded by mu

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;

  void release() {
    if (depth == 0) return;
    depth = 0;
    b_temp_free(temp);
    temp = nullptr;
    std::lock_guard<std::mutex> lock(mu);
    if (users > 0 && --users == 0) b_table_free();
  }
  ~ThreadState() { release(); }  // a thread that ended without a_finalize_thread()
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  if (state.depth++ > 0) return;
  state.temp = b_temp_alloc();
  std::lock_guard<std::mutex> lock(mu);
  if (users++ == 0) b_table_init();
}

void a_finalize_thread() {
  if (state.depth == 0) return;
  if (--state.depth > 0) return;
  state.depth = 1;
  state.release();
}

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(mu);
  if (users > 0) {
    users = 0;
    b_table_free();
  }
}

}
