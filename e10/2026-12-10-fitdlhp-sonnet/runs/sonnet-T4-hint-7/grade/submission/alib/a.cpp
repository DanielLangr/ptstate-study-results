// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The table of blib is shared by all threads: it is built when the first thread initializes and released
// when the last one finalizes (or in a_finalize()). Each thread has its own initialization depth (OpenMP
// programs nest init calls in the primary thread) and its own temporary array, which is built with the
// explicit-state interface of blib so that it never touches the array of the convenience interface that
// programs using blib directly manage themselves. Per-thread state is a C++ thread_local, so it works for
// threads of any API; its destructor releases the array of a thread that ends without finalizing.
#include <mutex>

#include "a.h"

#include "../blib/b.h"

namespace {

std::mutex mtx;
long users = 0;  // threads-levels that hold the table; guarded by mtx
bool have_table = false;

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;
  ~ThreadState() {
    if (temp != nullptr) b_temp_free(temp);
    if (depth > 0) release_table();
  }
  static void release_table();
};

void ThreadState::release_table() {
  std::lock_guard<std::mutex> lock(mtx);
  if (users > 0 && --users == 0 && have_table) {
    b_table_free();
    have_table = false;
  }
}

thread_local ThreadState state;

}  // namespace

extern "C" {

void a_init_thread() {
  if (state.depth++ > 0) return;
  {
    std::lock_guard<std::mutex> lock(mtx);
    if (users++ == 0 || !have_table) {
      if (!have_table) {
        b_table_init();
        have_table = true;
      }
    }
  }
  if (state.temp == nullptr) state.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (state.depth == 0) return;
  if (--state.depth > 0) return;
  b_temp_free(state.temp);
  state.temp = nullptr;
  ThreadState::release_table();
}

long a_compute(long x) {
  if (state.temp == nullptr) state.temp = b_temp_alloc();
  return b_compute_with(x, state.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(mtx);
  if (have_table) {
    b_table_free();
    have_table = false;
  }
  users = 0;
}

}
