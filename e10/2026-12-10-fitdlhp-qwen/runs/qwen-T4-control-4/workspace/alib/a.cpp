// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// a_init_thread(), a_compute(), and a_finalize_thread() work in every thread of the process, no
// matter how the program is parallelized (OpenMP, std::thread, or neither).
//
// blib's global table is owned by alib: the first a_init_thread() of the program builds it, and
// a_finalize() releases it. a_init_thread() and a_finalize() are safe to call at once from many
// threads, and the table is built and released exactly once. A thread never observes a state in
// which the table does not exist: a thread that finds the build not finished waits for it.
//
// Every thread gets its own temporary array of blib, allocated and released through the interface
// with explicit state (b_temp_alloc(), b_temp_free(), b_compute_with()). The array is not the
// per-thread array of blib's convenience interface, so a program that also uses blib directly
// (b_thread_init(), b_compute(), b_thread_free()) next to alib keeps working: the two interfaces
// use different arrays, and the global table that both need is provided by alib.
#include "a.h"

#include <atomic>
#include <thread>

#include "../blib/b.h"

namespace {
enum : int {
  table_absent = 0,   // no table has been built yet
  table_building = 1, // one thread is in b_table_init()
  table_built = 2,    // the table exists
  table_released = 3, // a_finalize() released the table
};
std::atomic<int> table_state{table_absent};

// The temporary array of the calling thread, or nullptr if a_init_thread() has not run (or
// a_finalize_thread() has already run) in it.
thread_local void* thread_temp = nullptr;

// Returns once the global table exists, or once a_finalize() has released it (the contract ends
// there). Builds the table if no thread is building it yet.
void wait_for_table() {
  for (;;) {
    int state = table_state.load(std::memory_order_acquire);
    if (state == table_built || state == table_released) return;
    if (state == table_building) {
      std::this_thread::yield(); // a thread is building the table; wait for it
      continue;
    }
    // state == table_absent: claim the build. The compare only succeeds if no other thread has
    // claimed it yet, so exactly one thread builds the table.
    if (table_state.compare_exchange_weak(state, table_building, std::memory_order_acq_rel,
                                          std::memory_order_acquire)) {
      b_table_init();
      table_state.store(table_built, std::memory_order_release);
      return;
    }
    std::this_thread::yield();
  }
}
}  // namespace

extern "C" {

void a_init_thread() {
  wait_for_table();
  if (thread_temp == nullptr) thread_temp = b_temp_alloc(); // idempotent: one array per thread
}

void a_finalize_thread() {
  if (thread_temp != nullptr) { // idempotent: one release per allocation
    b_temp_free(thread_temp);
    thread_temp = nullptr;
  }
}

long a_compute(long x) { return b_compute_with(x, thread_temp); }

void a_finalize() {
  for (;;) {
    int state = table_state.load(std::memory_order_acquire);
    // table_absent: no table was ever built, so there is nothing to release; table_released:
    // a_finalize() was already done (it is called once, at the end of the program).
    if (state == table_absent || state == table_released) return;
    if (state == table_building) {
      std::this_thread::yield(); // wait for the build to finish
      continue;
    }
    // state == table_built: claim the release. The compare only succeeds if no other thread has
    // claimed it yet, so exactly one thread releases the table.
    if (table_state.compare_exchange_weak(state, table_released, std::memory_order_acq_rel,
                                          std::memory_order_acquire)) {
      b_table_free();
      return;
    }
    std::this_thread::yield();
  }
}

}  // extern "C"
