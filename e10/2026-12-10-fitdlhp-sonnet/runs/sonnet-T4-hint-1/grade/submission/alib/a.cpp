// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The global table of blib is shared by all threads that use alib: it is built by the first
// a_init_thread() and released by the last a_finalize_thread() (reference count under a mutex), or by
// a_finalize(). Per-thread state is a C++ thread_local, so it works for threads of any threading API. Each
// thread has its own temporary array from blib's explicit-state interface, which leaves the array of
// blib's convenience interface (b_thread_init()) to programs that use blib directly. Calls nest per
// thread: only the outermost a_init_thread()/a_finalize_thread() pair acts.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex mu;
long refs = 0;        // threads (nesting levels collapsed) holding the table
unsigned long epoch = 1;  // incremented when a_finalize() releases the table by force

struct ThreadState {
  int depth = 0;
  unsigned long epoch = 0;
  void* temp = nullptr;

  void release() {
    if (depth == 0) return;
    depth = 0;
    b_temp_free(temp);
    temp = nullptr;
    std::lock_guard<std::mutex> lock(mu);
    if (epoch == ::epoch && --refs == 0) b_table_free();
  }
  ~ThreadState() { release(); }
};

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  ThreadState& s = state;
  if (s.depth++ > 0) return;
  s.temp = b_temp_alloc();
  std::lock_guard<std::mutex> lock(mu);
  if (refs++ == 0) b_table_init();
  s.epoch = epoch;
}

void a_finalize_thread() {
  ThreadState& s = state;
  if (s.depth == 0) return;
  if (--s.depth > 0) return;
  s.depth = 1;
  s.release();
}

long a_compute(long x) { return b_compute_with(x, state.temp); }

void a_finalize() {
  state.release();
  std::lock_guard<std::mutex> lock(mu);
  if (refs > 0) {
    b_table_free();
    refs = 0;
    ++epoch;
  }
}

}
