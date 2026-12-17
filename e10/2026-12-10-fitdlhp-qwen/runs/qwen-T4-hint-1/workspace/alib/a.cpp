// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The global table of blib is process-wide and at most one may exist at any time, but blib neither
// checks in b_table_init() whether one exists nor tells us whether one exists, so alib tracks the
// table itself: the first a_init_thread() builds it (under a mutex, so concurrent callers are
// ordered and every caller sees a fully built table when it returns) and a_finalize() releases it.
//
// Each thread's temporary array is kept in alib's own thread-local storage and used through the
// explicit interface of blib (b_temp_alloc(), b_compute_with(), b_temp_free()). That keeps alib out
// of the state of blib's convenience interface, so a program that also uses blib directly with
// b_thread_init()/b_compute()/b_thread_free() is unaffected. The explicit interface is also what
// makes a_init_thread() idempotent, as required: the primary thread of an OpenMP program calls it
// in the main thread and again in every parallel region, and b_thread_init() would leak the array
// on every repeated call.
#include "a.h"

#include "../blib/b.h"

#include <mutex>

namespace {

std::mutex table_mutex;
bool table_built = false;

thread_local void* tls_temp = nullptr;

}  // namespace

extern "C" {

void a_init_thread() {
  {
    std::lock_guard<std::mutex> lock(table_mutex);
    if (!table_built) {
      b_table_init();
      table_built = true;
    }
  }
  if (tls_temp == nullptr) tls_temp = b_temp_alloc();
}

long a_compute(long x) { return b_compute_with(x, tls_temp); }

void a_finalize_thread() {
  if (tls_temp != nullptr) {
    b_temp_free(tls_temp);
    tls_temp = nullptr;
  }
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}
