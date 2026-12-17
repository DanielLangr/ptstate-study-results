// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib works with any threading model (OpenMP, std::thread, ...). It does not use blib's per-thread
// convenience interface, which a program may use directly next to alib; each thread that uses alib owns a
// temporary array of the explicit-state interface instead. The global table is shared by all threads that
// are between a_init_thread() and a_finalize_thread(): the first one builds it, the last one releases it.
// a_init_thread() calls nest per thread, so the primary thread of an OpenMP team may call it again.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex mtx;
long users = 0;          // threads (or temporary uses) that need the table
bool table_built = false;

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;
};
thread_local ThreadState tls;

void table_acquire() {
  std::lock_guard<std::mutex> lock(mtx);
  if (users++ == 0 && !table_built) {
    b_table_init();
    table_built = true;
  }
}

void table_release() {
  std::lock_guard<std::mutex> lock(mtx);
  if (--users == 0 && table_built) {
    b_table_free();
    table_built = false;
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  if (tls.depth++ > 0) return;
  table_acquire();
  tls.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (tls.depth == 0 || --tls.depth > 0) return;
  b_temp_free(tls.temp);
  tls.temp = nullptr;
  table_release();
}

long a_compute(long x) {
  if (tls.temp != nullptr) return b_compute_with(x, tls.temp);
  // Thread without a_init_thread(): use a temporary state for this call.
  table_acquire();
  void* temp = b_temp_alloc();
  long r = b_compute_with(x, temp);
  b_temp_free(temp);
  table_release();
  return r;
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(mtx);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
  users = 0;
}

}
