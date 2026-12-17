// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib hides blib's global table and its temporary arrays behind the four functions of alib/a.h, for
// threads of any origin (OpenMP parallel regions of any compiler and runtime, std::thread, ...). It
// does not use OpenMP itself, so it behaves the same whether or not the program is parallelized with
// OpenMP.
//
// Rules of blib (blib/b.h) that this file upholds:
//   - the global table: b_table_init() does not check whether a table exists, and at most one table
//     may exist at any time. alib builds a table only when the registry of alib threads is empty and
//     no table is recorded, and releases it when the registry becomes empty (and in a_finalize()).
//     All of these transitions happen under the one mutex of alib, so a table is never built while
//     another one exists, and it exists during every a_compute(): a thread computes only between its
//     a_init_thread() and its a_finalize_thread(), and in that window it holds a registry entry,
//     while the table is released only when the registry is empty.
//   - temporary arrays: alib builds one array per alib thread through the explicit-state interface
//     (b_temp_alloc/b_temp_free) and stores it only in the thread-local storage of that thread, so an
//     array is used by exactly one thread at a time, and only while that thread is between its
//     a_init_thread() and its a_finalize_thread(). alib never uses blib's per-thread interface
//     (b_thread_init/b_thread_free), so the thread-local array of blib that threads which use blib
//     directly manage themselves is untouched by alib, and alib and such threads do not disturb each
//     other.
//   - nothing is left behind: a thread that leaves without calling a_finalize_thread() (or that ends
//     as an idle worker of a runtime) leaves its array in the registry, and a_finalize() releases
//     every remaining array and the table, so that after a_finalize() no table and no temporary
//     array of blib built through alib exists any more.
//
// a_compute() takes no lock: it reads only the thread-local array of its own thread and the table
// pointer of blib, both of which are valid for the whole window of the thread, as shown above.
#include "a.h"

#include <mutex>
#include <vector>

extern "C" {
#include "../blib/b.h"
}

namespace {

std::mutex g_mtx;  // the one lock of alib: every transition of the registry, of the table, and of the
                   // temporary arrays happens under it
bool g_table = false;  // true while the table of blib is built
std::vector<void*> g_arrays;  // temporary arrays of blib held by alib: one per alib thread that has
                              // called a_init_thread() and has not called a_finalize_thread() yet

thread_local void* tl_array = nullptr;  // the temporary array of blib of this thread, null while this
                                        // thread is not between its a_init_thread() and
                                        // a_finalize_thread()

// Releases the array (this thread has stopped using it), removes it from the registry, and, if this
// was the last one, releases the table. Called with g_mtx held.
void release_array(void* array) {
  bool found = false;
  for (size_t i = 0; i < g_arrays.size(); ++i) {
    if (g_arrays[i] == array) {
      g_arrays.erase(g_arrays.begin() + i);
      found = true;
      break;
    }
  }
  if (found) b_temp_free(array);
  if (g_arrays.empty() && g_table) {
    // No alib thread remains: the table is released now, and no thread is left that computes.
    b_table_free();
    g_table = false;
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  if (tl_array != nullptr) return;  // this thread is already an alib thread: keep its array
  std::lock_guard<std::mutex> lock(g_mtx);
  if (g_arrays.empty() && !g_table) {
    // The registry is empty, so no table exists: none was built while another existed.
    b_table_init();
    g_table = true;
  }
  // The array is built before this thread can compute (a_compute runs only after this function
  // returns), and it is stored only in the thread-local storage of this thread.
  void* array = b_temp_alloc();
  tl_array = array;
  g_arrays.push_back(array);
}

void a_finalize_thread() {
  if (tl_array == nullptr) return;  // this thread is not an alib thread: nothing to release
  std::lock_guard<std::mutex> lock(g_mtx);
  void* array = tl_array;
  tl_array = nullptr;  // this thread stops using its array before it is released
  release_array(array);
}

long a_compute(long x) {
  // This thread is an alib thread (the contract: a_compute runs only in threads that have called
  // a_init_thread() and have not called a_finalize_thread()), so its array exists and is used by no
  // other thread, and the table exists; both are released only after this thread has left, under the
  // same mutex that guards this window. No lock is needed.
  if (tl_array == nullptr) return -1;  // defensive: this thread is not an alib thread
  return b_compute_with(x, tl_array);
}

void a_finalize() {
  // The contract: called once, at the end of the program, when every thread that used alib has left
  // or is an idle worker of a runtime that has already called a_finalize_thread(). alib is done:
  // release every array that a thread has not released on its own, and the table, so that nothing of
  // blib is left behind.
  std::lock_guard<std::mutex> lock(g_mtx);
  for (void* array : g_arrays) b_temp_free(array);
  g_arrays.clear();
  if (g_table) {
    b_table_free();
    g_table = false;
  }
  // The caller's own array was released in the sweep: clear the thread-local pointer, so that a
  // later stray a_compute() of this thread is detected instead of using a released array.
  tl_array = nullptr;
}

}  // extern "C"
