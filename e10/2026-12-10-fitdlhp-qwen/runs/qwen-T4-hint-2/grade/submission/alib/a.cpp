// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The state of blib is managed so that alib works from threads of any threading API (the threads of
// an OpenMP team, std::thread, ...), including threads that also use blib directly:
//
// - The global table of blib is shared by all threads of the process, and at most one may exist at
//   any time. a_init_thread() builds it, if it does not exist yet, and a_finalize() releases it. It
//   is never released while a thread might still be computing, so it exists during every
//   computation. The lock ensures that b_table_init() and b_table_free(), which are to be called by
//   one thread, never run in two threads at the same time.
//
// - The per-thread arrays of blib are created and released through its explicit interface
//   (b_temp_alloc(), b_temp_free(), b_compute_with()) and live in alib's own thread-local state.
//   blib's convenience interface (b_thread_init(), b_thread_free()) is not used, so the
//   thread-local state of blib is left free for a thread that also uses blib directly, and the
//   array of alib of a thread is never used by another thread.
//
// - a_init_thread() is idempotent: a thread that calls it again before a_finalize_thread() (the
//   primary thread of an OpenMP program calls it in main and once more at the start of every
//   parallel region, and a worker thread enters a new region) reuses its array instead of leaking
//   it. If a thread ends without a_finalize_thread(), its array is released by the end of the
//   thread.
#include "a.h"

#include "../blib/b.h"

#include <mutex>

namespace {
// The table of blib: one per process, it must exist during every computation.
std::mutex table_mutex;
bool table_built = false;

struct Tls {
  void* temp = nullptr;  // blib array owned by the thread; null if it does not use alib.
  ~Tls() {               // Releases the array if the thread ends without a_finalize_thread().
    if (temp != nullptr) b_temp_free(temp);
  }
};
thread_local Tls tls;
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
  if (tls.temp == nullptr) tls.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (tls.temp != nullptr) {
    b_temp_free(tls.temp);
    tls.temp = nullptr;
  }
}

long a_compute(long x) { return b_compute_with(x, tls.temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}
