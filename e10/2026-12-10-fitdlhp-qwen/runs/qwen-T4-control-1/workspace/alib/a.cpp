// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib works for programs that are parallelized with OpenMP and for programs that are not
// (e.g. std::thread), so it does not use OpenMP constructs of its own; it is thread-safe through
// std::mutex and thread-local state.
//
// Per-thread temporary arrays: alib keeps one array per thread, built and released with the
// explicit-state interface of blib (b_temp_alloc(), b_temp_free(), b_compute_with()) and stored in
// its own thread-local. It never touches the convenience interface (b_thread_init(),
// b_thread_free()): that array lives in blib's own thread-local, and b_thread_init() is not
// idempotent, so reusing it would leak an array when a thread calls a_init_thread() again while it
// still holds one (as the primary thread of an OpenMP program does in every region) and would
// clobber the array of a thread that also uses blib directly.
//
// Global table: at most one may exist at any time, and it must exist during every a_compute(). It
// is built once, by the first call of a_init_thread() that finds none, and it is released by
// a_finalize(), which is called once at the end of the program, when no thread uses alib any more.
// a_finalize_thread() does not release it, because one thread finishing alib does not mean that no
// other thread is using it. state_mtx serializes the build and the release, so b_table_init() is
// never called while a table exists and b_table_free() is never called concurrently with it.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {
std::mutex state_mtx;
bool table_ready = false;    // a table of blib exists
thread_local void* tls_temp; // temporary array of the calling thread, or nullptr
}  // namespace

extern "C" {

void a_init_thread() {
  // Build the temporary array of this thread if it does not have one already: a thread may
  // finalize and start again (threads of successive OpenMP regions), and it may call
  // a_init_thread() again while it still holds its array.
  if (tls_temp == nullptr) {
    tls_temp = b_temp_alloc();
  }
  std::lock_guard<std::mutex> lock(state_mtx);
  if (!table_ready) {
    b_table_init();
    table_ready = true;
  }
}

void a_finalize_thread() {
  if (tls_temp != nullptr) {
    b_temp_free(tls_temp);
    tls_temp = nullptr;
  }
}

long a_compute(long x) { return b_compute_with(x, tls_temp); }

void a_finalize() {
  std::lock_guard<std::mutex> lock(state_mtx);
  if (table_ready) {
    b_table_free();
    table_ready = false;
  }
}

}  // extern "C"
