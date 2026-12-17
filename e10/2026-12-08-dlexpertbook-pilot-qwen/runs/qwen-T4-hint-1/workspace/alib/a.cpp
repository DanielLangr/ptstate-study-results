// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The four calls are safe for threads of any origin: OpenMP teams of any compiler and runtime,
// threads the program creates itself (std::thread and friends), or a mix. They depend only on
// pthread and on C++11 concurrency primitives, not on the OpenMP runtime, so they work the same in
// an OpenMP parallel region as in an ordinary thread.
//
// Table. blib allows at most one table, b_table_init() does not check whether one exists, and no
// computation works without it. alib therefore builds the table exactly once, at the first
// a_init_thread(), and releases it exactly once, in a_finalize(). At that point, as the interface
// documents, every other thread that used alib has ended or is idle, and the program is over, so
// the table is used neither before it is built nor after it is released, and no table is ever
// built while another one exists. Holding the table until a_finalize() also keeps it alive for
// programs that use blib directly in their threads: their b_compute() needs it just as much as
// a_compute() does. b_table_free() is idempotent, so a_finalize() is safe even if the table has
// never been built or has been released already.
//
// Arrays. alib never touches blib's per-thread state: it keeps its own arrays, allocated with the
// explicit interface b_temp_alloc() and used with b_compute_with(). A program that also uses blib
// directly in its threads (b_thread_init(), b_compute(), b_thread_free()) is not disturbed: the
// two libraries keep their own arrays, and blib's convenience interface keeps working next to
// alib's.
//
// A thread that calls a_init_thread() may call it again while it is still using alib, and then
// only then is it done with it: the primary thread initializes before the first parallel region
// and once more in every region it is a team of (a thread of a nested region is a thread of the
// outer one, and the calls of the two regions interleave). alib therefore counts, per thread,
// the a_init_thread()s not yet matched by a_finalize_thread(); an array is allocated when the
// count goes from 0 to 1 and released when it comes back to 0, so the array outlives the regions
// nested in the thread's alib use. Repeated a_init_thread() without finalizing is harmless: the
// array is kept, and the final a_finalize_thread() or the thread exit releases it.
//
// Every array alib allocates is recorded in a global set, so it can be released even by a thread
// other than the one that used it: a_finalize_thread() releases the array of a thread that is
// done with alib, a thread-exit handler releases the array of a thread that ended without
// finalizing, and a_finalize() releases whatever is left, so nothing is ever lost. No array is
// released while a live thread could still use it: the first two cases run in the thread that is
// done with alib, and a_finalize() is called when every other thread that used alib has ended or
// is idle.
#include "a.h"

#include "../blib/b.h"

#include <mutex>
#include <unordered_set>
#include <vector>

namespace {

// Builds the table of blib exactly once. The fast path is the one of std::call_once.
void build_table_once() {
  static std::once_flag done;
  std::call_once(done, b_table_init);
}

// Every array alib has allocated and not yet released, guarded by array_mutex.
std::mutex array_mutex;
std::unordered_set<void*> arrays;

void* allocate_array() {
  void* a = b_temp_alloc();
  std::lock_guard<std::mutex> l(array_mutex);
  arrays.insert(a);
  return a;
}

bool release_array(void* a) {
  if (a == nullptr) return false;
  std::lock_guard<std::mutex> l(array_mutex);
  if (arrays.erase(a) == 0) return false;  // already released
  b_temp_free(a);
  return true;
}

// State of the calling thread: its array (null while tls_depth is 0) and the number of
// a_init_thread()s not yet matched by a_finalize_thread() (see the file header).
thread_local void* tls_array = nullptr;
thread_local int tls_depth = 0;

// Releases the array of a thread that ends while still using alib (unmatched a_init_thread());
// the thread is then done with alib, so its array is free to release. For a balanced thread this
// is a no-op.
struct ThreadGuard {
  ~ThreadGuard() {
    if (tls_depth > 0) {
      tls_depth = 0;
      release_array(tls_array);
      tls_array = nullptr;
    }
  }
};
thread_local ThreadGuard tls_guard;

}  // namespace

extern "C" {

void a_init_thread() {
  build_table_once();
  if (tls_depth++ == 0) tls_array = allocate_array();
}

void a_finalize_thread() {
  if (tls_depth > 0 && --tls_depth == 0) {
    release_array(tls_array);
    tls_array = nullptr;
  }
}

long a_compute(long x) { return b_compute_with(x, tls_array); }

void a_finalize() {
  std::vector<void*> rest;
  {
    std::lock_guard<std::mutex> l(array_mutex);
    rest.assign(arrays.begin(), arrays.end());
    arrays.clear();
  }
  for (void* a : rest) b_temp_free(a);
  b_table_free();
}

}  // extern "C"
