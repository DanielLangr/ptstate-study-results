// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib works for any threading model that lets each user thread call a_init_thread()/
// a_finalize_thread() around its use of a_compute(): OpenMP teams, std::thread, and friends.
//
// blib (b.h) rules that alib must honour:
//   * There is exactly one global table. b_table_init() does not check for an existing table, so it
//     may run only once; b_table_free() releases it. The table must exist during every computation and
//     at most one table may exist at any time.
//   * The convenience array interface (b_thread_init/b_thread_free/b_compute) is not thread-safe for
//     alib's purposes: it stores the array in blib's own thread-local, which a program that uses blib
//     directly also relies on, and b_thread_init() is not idempotent. So alib uses the explicit-state
//     interface (b_temp_alloc/b_temp_free/b_compute_with) and keeps one array per alib user thread in
//     its own thread-local. An array is never shared between threads, as required.
//
// Consequences of this design:
//   * The table is built on the first a_init_thread() and released by a_finalize(), independently of
//     how many threads or parallel regions run in between. b_table_init/b_table_free each run exactly
//     once, guarded by a mutex so concurrent a_init_thread()/a_finalize() calls cannot race.
//   * a_init_thread()/a_finalize_thread() are idempotent per thread, so a thread that serves several
//     regions (an OpenMP worker) or several jobs (a std::thread) does not leak its array.

#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {
// This thread's alib temporary array, from b_temp_alloc(). nullptr until a_init_thread() has run in
// this thread. Never shared with another thread, per blib's rules for b_compute_with().
thread_local void* alib_temp = nullptr;

// Serialises access to blib's single global table, which is not safe to build or release from two
// threads at once.
std::mutex table_mutex;
bool table_live = false;  // true once b_table_init() has run and before b_table_free()
}  // namespace

extern "C" {

void a_init_thread() {
  // Make sure the global table exists, building it exactly once.
  {
    std::lock_guard<std::mutex> g(table_mutex);
    if (!table_live) {
      b_table_init();
      table_live = true;
    }
  }
  // Give this thread its own temporary array (explicit interface), once per thread.
  if (alib_temp == nullptr)
    alib_temp = b_temp_alloc();
}

long a_compute(long x) { return b_compute_with(x, alib_temp); }

void a_finalize_thread() {
  if (alib_temp != nullptr) {
    b_temp_free(alib_temp);
    alib_temp = nullptr;
  }
}

void a_finalize() {
  // Release the global table exactly once; all computations are done by contract.
  std::lock_guard<std::mutex> g(table_mutex);
  if (table_live) {
    b_table_free();
    table_live = false;
  }
}

}  // extern "C"
