// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works with OpenMP threads, std::thread, and any other threads. Every thread that calls a_init_thread()
// gets its own blib temporary array through the explicit-state interface of blib, so alib never touches
// the thread-local array of blib's convenience interface that a host program may use itself. Calls nest
// per thread. The table is built by the first thread that needs it, is shared by all threads, and is
// released by a_finalize().
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {
std::mutex mtx;
bool table_built = false;
long users = 0;  // threads that are between a_init_thread() and their last a_finalize_thread()

thread_local void* tls_temp = nullptr;
thread_local long tls_depth = 0;
}  // namespace

extern "C" {

void a_init_thread() {
  if (tls_depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(mtx);
    if (!table_built) {
      b_table_init();
      table_built = true;
    }
    ++users;
  }
  tls_temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (tls_depth == 0 || --tls_depth > 0) return;
  b_temp_free(tls_temp);
  tls_temp = nullptr;
  std::lock_guard<std::mutex> lock(mtx);
  --users;
}

long a_compute(long x) { return b_compute_with(x, tls_temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(mtx);
  if (users == 0 && table_built) {
    b_table_free();
    table_built = false;
  }
}

}
