// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Each thread that calls a_init_thread() owns a temporary array of blib (explicit-state interface, so
// blib's own per-thread array, which programs may use directly, is never touched). Nested
// a_init_thread() calls in a thread are counted per thread. The global table is shared: it is built when
// the first thread enters and released when the last thread leaves (or in a_finalize()). No OpenMP
// constructs are used, so any threading API works.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex mtx;
long threads_in = 0;      // threads currently holding the table
bool table_built = false;
unsigned long generation = 0;  // incremented by a_finalize()

// Trivial types only: no dynamic TLS initialization or destructors.
thread_local void* tls_temp = nullptr;
thread_local long tls_depth = 0;
thread_local unsigned long tls_generation = 0;

}  // namespace

extern "C" {

void a_init_thread() {
  if (tls_depth > 0 && tls_generation == generation) {
    ++tls_depth;
    return;
  }
  if (tls_temp != nullptr) {  // left over from before a_finalize()
    b_temp_free(tls_temp);
    tls_temp = nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(mtx);
    if (threads_in++ == 0 && !table_built) {
      b_table_init();
      table_built = true;
    }
    tls_generation = generation;
  }
  tls_temp = b_temp_alloc();
  tls_depth = 1;
}

void a_finalize_thread() {
  if (tls_depth == 0) return;
  if (--tls_depth > 0) return;
  b_temp_free(tls_temp);
  tls_temp = nullptr;
  std::lock_guard<std::mutex> lock(mtx);
  if (tls_generation != generation) return;  // a_finalize() already released everything
  if (--threads_in == 0 && table_built) {
    b_table_free();
    table_built = false;
  }
}

long a_compute(long x) { return b_compute_with(x, tls_temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(mtx);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
  threads_in = 0;
  ++generation;
}

}
