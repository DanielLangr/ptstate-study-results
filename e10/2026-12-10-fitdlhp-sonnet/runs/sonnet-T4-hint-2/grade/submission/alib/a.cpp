// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The global table of blib is shared by all threads that are between a_init_thread() and
// a_finalize_thread(): it is built when the first such thread appears and released when the last one
// leaves (a reference count under a mutex), so it works with any threading API, nested or repeated calls,
// and without relying on OpenMP constructs.
//
// Each thread owns a temporary array built with the explicit-state interface of blib, so the array that
// the convenience interface (b_thread_init()) may hold for a program's own use is never touched. Calls of
// a_init_thread() in one thread nest: only the outermost pair builds and releases the array.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex mtx;
long users = 0;  // threads currently between a_init_thread() and a_finalize_thread()

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;
  ~ThreadState() {
    // A thread that ends without a_finalize_thread() must not leak its array.
    if (temp != nullptr) b_temp_free(temp);
  }
};
thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  ThreadState& s = state;
  if (s.depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(mtx);
    if (users++ == 0) b_table_init();
  }
  s.temp = b_temp_alloc();
}

void a_finalize_thread() {
  ThreadState& s = state;
  if (s.depth == 0 || --s.depth > 0) return;
  b_temp_free(s.temp);
  s.temp = nullptr;
  std::lock_guard<std::mutex> lock(mtx);
  if (users > 0 && --users == 0) b_table_free();
}

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(mtx);
  if (users > 0) {
    users = 0;
    b_table_free();
  }
}

}
