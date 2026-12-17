// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib must work from threads of any origin (OpenMP parallel regions of any compiler or runtime,
// std::thread, ...), so it does not rely on OpenMP constructs. Instead:
//
// - Each alib thread keeps its own blib temporary array in C++ thread-local storage and reaches it
//   through blib's explicit array interface (b_temp_alloc/b_temp_free/b_compute_with). The array is
//   built on first use in a_init_thread(), is used by its thread only, and is released in
//   a_finalize_thread() or, if the thread ends without calling it, by the destructor of the
//   thread-local state. The convenience interface of blib (b_thread_init/b_thread_free) is left
//   untouched, so a program that uses blib directly in its own threads is not disturbed.
//
// - The global table of blib is built by exactly one thread, under a mutex, when no table exists
//   yet, so that at most one table exists at any time and none is built while another one exists.
//   It is released by a_finalize(), which runs when no thread uses alib any more.
#include "a.h"

#include "../blib/b.h"

#include <mutex>

namespace {

std::mutex table_mutex;  // serializes building and releasing the global table of blib
bool table_built = false;

// The temporary array of the calling thread. Owned by this thread alone: it is accessed through
// b_compute_with() only here, and released when the thread finalizes or ends.
struct ThreadState {
  void* temp = nullptr;
  ~ThreadState() {
    if (temp != nullptr) b_temp_free(temp);
  }
};

ThreadState& state() {
  static thread_local ThreadState s;
  return s;
}

void ensure_table() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (!table_built) {  // b_table_init() does not check: call it only when no table exists
    b_table_init();
    table_built = true;
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  ensure_table();
  ThreadState& s = state();
  if (s.temp == nullptr)  // idempotent: reinitializing a thread reuses its array
    s.temp = b_temp_alloc();
}

void a_finalize_thread() {
  ThreadState& s = state();
  if (s.temp != nullptr) {
    b_temp_free(s.temp);
    s.temp = nullptr;
  }
}

long a_compute(long x) {
  ThreadState& s = state();
  if (s.temp == nullptr) return -1;  // not initialized in this thread: as blib does without an array
  return b_compute_with(x, s.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (table_built) {
    b_table_free();
    table_built = false;
  }
}

}  // extern "C"
