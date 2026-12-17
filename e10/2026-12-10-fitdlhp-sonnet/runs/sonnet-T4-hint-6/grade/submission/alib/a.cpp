// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The global table of blib is shared by all threads and reference-counted: it is built by the a_init_thread()
// that raises the count from 0 to 1 and released by the a_finalize_thread() that lowers it to 0. The
// temporary array of a thread is built with the explicit-state interface of blib and kept in alib's own
// thread-local state, so that it neither depends on OpenMP nor interferes with a program that uses the
// convenience interface of blib (b_thread_init() etc.) in the same thread.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex table_mutex;
long table_refs = 0;      // guarded by table_mutex
unsigned long epoch = 0;  // guarded by table_mutex; changed by a_finalize()

void table_acquire(unsigned long& thread_epoch) {
  std::lock_guard<std::mutex> lock(table_mutex);
  thread_epoch = epoch;
  if (table_refs++ == 0) b_table_init();
}

void table_release(unsigned long thread_epoch) {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (thread_epoch != epoch || table_refs == 0) return;  // table was released by a_finalize()
  if (--table_refs == 0) b_table_free();
}

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;  // a_init_thread() calls not yet matched by a_finalize_thread()
  unsigned long epoch = 0;

  void init() {
    if (depth++ > 0) return;
    table_acquire(epoch);
    temp = b_temp_alloc();
  }
  void finalize() {
    if (depth == 0) return;
    if (--depth > 0) return;
    b_temp_free(temp);
    temp = nullptr;
    table_release(epoch);
  }
  // A thread that ends without finalizing does not leak its array or its table reference.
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

long a_compute(long x) {
  if (state.depth == 0) state.init();  // implicit init; released at a_finalize_thread() or thread end
  return b_compute_with(x, state.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_refs > 0) b_table_free();
  table_refs = 0;
  ++epoch;
}

}
