// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// The table of blib is shared: it is built when the first thread starts using alib and released when the
// last one stops (a count of active threads, under a mutex). Each thread has its own temporary array, made
// with blib's explicit-state interface, so alib never touches the array of blib's convenience interface
// (which programs may use directly). Per-thread state is a thread_local object, which works for threads
// created by any API (OpenMP, std::thread, pthreads); nested init/finalize calls in a thread are counted.
#include "a.h"

#include <mutex>

#include "../blib/b.h"

namespace {

std::mutex g_mutex;
long g_active = 0;  // threads with an active a_init_thread()
bool g_table = false;

void thread_enter() {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_active;
  if (!g_table) {
    b_table_init();
    g_table = true;
  }
}

void thread_leave() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_active > 0) --g_active;
  if (g_active == 0 && g_table) {
    b_table_free();
    g_table = false;
  }
}

struct ThreadState {
  long depth = 0;
  void* temp = nullptr;

  void acquire() {
    if (depth++ == 0) {
      thread_enter();
      temp = b_temp_alloc();
    }
  }
  void release() {
    if (depth == 0) return;
    if (--depth == 0) drop();
  }
  void drop() {
    b_temp_free(temp);
    temp = nullptr;
    depth = 0;
    thread_leave();
  }
  // A thread that ends without a_finalize_thread() does not leak.
  ~ThreadState() {
    if (depth > 0) drop();
  }
};

thread_local ThreadState t_state;

}  // namespace

extern "C" {

void a_init_thread() { t_state.acquire(); }

void a_finalize_thread() { t_state.release(); }

long a_compute(long x) {
  if (t_state.depth == 0) t_state.acquire();  // used without a_init_thread(): initialize implicitly
  return b_compute_with(x, t_state.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_table) {
    b_table_free();
    g_table = false;
  }
}

}
