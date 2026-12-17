// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib works for threads of any origin (OpenMP teams, std::thread, ...), so it does not rely on an
// OpenMP team; it manages the state of blib itself:
//
// The global table of blib is owned by alib. It is built once, in the first a_init_thread(), and
// released once, in a_finalize(); a flag under a mutex guarantees that no table is built while
// another one exists and that the same thread alone calls the table functions of blib. The table
// therefore exists during every a_compute().
//
// Every thread that uses alib gets its own temporary array of blib, taken from the interface with
// explicit state (b_temp_alloc(), b_compute_with(), b_temp_free()) and kept in a thread_local of
// alib. The per-thread slot of blib is left alone, so a program that uses blib's own per-thread
// functions in the same threads is not disturbed. a_init_thread() is idempotent: a thread that is
// initialized again (e.g. the primary thread, which initializes before the first region and again
// in each region) keeps its array instead of leaking it, and a_finalize_thread() releases it.

#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex table_mu;
bool table_built = false;  // guarded by table_mu
thread_local void* tls_temp = nullptr;  // the temporary array of blib of this thread, or null

}  // namespace

extern "C" {

void a_init_thread() {
  {
    std::lock_guard<std::mutex> lk(table_mu);
    if (!table_built) {
      b_table_init();
      table_built = true;
    }
  }
  if (tls_temp == nullptr) tls_temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (tls_temp != nullptr) {
    b_temp_free(tls_temp);
    tls_temp = nullptr;
  }
}

long a_compute(long x) { return b_compute_with(x, tls_temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lk(table_mu);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}  // extern "C"
