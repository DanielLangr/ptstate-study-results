// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The runtime-independent design: the global table of blib is shared by all threads that are initialized
// in alib and is built by the first of them and released by the last. Every thread keeps an init depth
// (OpenMP programs call a_init_thread() twice in the primary thread) and its own temporary array, obtained
// through the explicit-state interface of blib, so that the per-thread array of blib's convenience
// interface, which programs may use directly, is left alone.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {
std::mutex mu;
long users = 0;  // threads currently initialized in alib; guarded by mu

thread_local int depth = 0;
thread_local void* temp = nullptr;
}  // namespace

extern "C" {

void a_init_thread() {
  if (depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(mu);
    if (users++ == 0) b_table_init();
  }
  temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (depth == 0 || --depth > 0) return;
  b_temp_free(temp);
  temp = nullptr;
  std::lock_guard<std::mutex> lock(mu);
  if (--users == 0) b_table_free();
}

long a_compute(long x) { return b_compute_with(x, temp); }

void a_finalize() {}

}
