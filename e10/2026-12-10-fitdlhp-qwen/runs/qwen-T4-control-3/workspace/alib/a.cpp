// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// blib has one global table and per-thread temporary arrays; alib owns the lifecycle of both so
// that its four functions work no matter how the host program is parallelized -- OpenMP or
// std::thread -- and never use OpenMP constructs of their own:
//
//   - the table is built exactly once, by the first thread that needs it (a_init_thread() or
//     a_compute()), and is released only by a_finalize(); a second use of alib after a_finalize()
//     builds it again. All of this is guarded by a mutex, so it is safe in any threading model;
//   - every thread gets its own temporary array, allocated with b_temp_alloc() and kept in this
//     library's own thread-local storage -- never in the one of blib -- so programs that also call
//     b_thread_init(), b_compute(), and b_thread_free() themselves are not disturbed;
//   - a thread uses its array only through b_compute_with(), in that thread, so an array is never
//     used by two threads at the same time.

#include "a.h"

#include <atomic>
#include <mutex>

#include "../blib/b.h"

namespace {

enum State { no_table = 0, has_table = 1 };

std::atomic<int> state{no_table};
std::mutex table_mutex;

/* The temporary array of the calling thread. Its destructor releases an array that the thread did
 * not release with a_finalize_thread() before it ended. */
struct ThreadTemp {
  void* temp = nullptr;
  ~ThreadTemp() {
    if (temp != nullptr) {
      b_temp_free(temp);
      temp = nullptr;
    }
  }
};
thread_local ThreadTemp tls;

/* Builds the blib table if there is none, so that afterwards one exists. */
void ensure_table() {
  if (state.load(std::memory_order_acquire) == has_table) return;
  std::lock_guard<std::mutex> lock(table_mutex);
  if (state.load(std::memory_order_acquire) != has_table) {
    b_table_init();
    state.store(has_table, std::memory_order_release);
  }
}

}  // namespace

extern "C" {

void a_init_thread() {
  ensure_table();
  if (tls.temp == nullptr) tls.temp = b_temp_alloc();
}

void a_finalize_thread() {
  if (tls.temp != nullptr) {
    b_temp_free(tls.temp);
    tls.temp = nullptr;
  }
}

long a_compute(long x) {
  ensure_table();
  if (tls.temp == nullptr) tls.temp = b_temp_alloc();
  return b_compute_with(x, tls.temp);
}

void a_finalize() {
  std::lock_guard<std::mutex> lock(table_mutex);
  if (state.load(std::memory_order_acquire) == has_table) {
    b_table_free();
    state.store(no_table, std::memory_order_release);
  }
}

}
