// Simulates the threads that a front end cannot reach (oneTBB workers, the threads of the parallel
// algorithms of the C++ standard library): long-lived worker threads that execute bracketed tasks
// (host_thread_begin()/host_thread_end() at the boundaries of every task) and that outlive
// host_main_end(). oneTBB is not installed in this environment, so this program plays its part in the
// runs of the scenarios; the parallel-algorithm front ends run on the same kind of pool.
//
// Checks:
//   - the results are correct while the pool works, across tasks and across workers;
//   - after host_main_end() (workers still alive) no state and no table is left: the states of the
//     idle workers were released by host_main_end() (T3);
//   - the workers keep working after host_main_end(): they create new states and get correct results;
//   - when the pool ends at the very end of the program, nothing is left and nothing is used twice.
//
// in_layer counts the workers between taking an item and finishing its task; it is changed under the
// same lock as the queue, so "queue empty and in_layer zero" means no worker holds an item and none is
// inside the layer.
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "engine.hpp"

#include "diag.h"

namespace {
struct Pool {
  std::mutex m;
  std::condition_variable cv;
  std::vector<long> items;
  bool stop = false;
};

int failures = 0;
std::atomic<int> in_layer{0};

void enqueue(Pool& pool, long from, long to) {
  {
    std::lock_guard<std::mutex> lock(pool.m);
    for (long i = from; i < to; ++i) pool.items.push_back(i);
  }
  pool.cv.notify_all();
}

// Wait until the queue is empty and no worker is inside the layer.
void drain(Pool& pool) {
  for (;;) {
    bool empty;
    {
      std::lock_guard<std::mutex> lock(pool.m);
      empty = pool.items.empty();
    }
    if (empty && in_layer.load(std::memory_order_acquire) == 0) return;
    std::this_thread::yield();
  }
}
}  // namespace

int main() {
  Pool pool;
  const int kWorkers = 4;
  std::vector<std::thread> workers;
  for (int w = 0; w < kWorkers; ++w)
    workers.emplace_back([&pool] {
      for (;;) {
        long item;
        {
          std::unique_lock<std::mutex> lock(pool.m);
          pool.cv.wait(lock, [&pool] { return pool.stop || !pool.items.empty(); });
          if (pool.stop && pool.items.empty()) return;
          in_layer.fetch_add(1, std::memory_order_release);
          item = pool.items.front();
          pool.items.erase(pool.items.begin());
        }
        engine::host_thread_begin();  // the start of every task
        if (engine::evaluate(item) != 2 * item + 1) ++failures;
        engine::host_thread_end();  // the end of the task; the worker may run again or stay idle
        in_layer.fetch_sub(1, std::memory_order_release);
      }
    });

  // Phase 1: the pool works; every task is bracketed and gets the right result.
  enqueue(pool, 0, 2000);
  drain(pool);
  if (xlib_diag_states_alive() != 0 || failures != 0) {
    std::fprintf(stderr, "pool_test: phase 1: states %ld, failures %d\n", xlib_diag_states_alive(),
                 failures);
    ++failures;
  }

  // Phase 2: the main thread finalizes while the workers are still alive and idle.
  engine::host_main_end();
  if (xlib_diag_states_alive() != 0) {
    std::fprintf(stderr, "pool_test: phase 2: %ld state(s) left after host_main_end\n",
                 xlib_diag_states_alive());
    ++failures;
  }
  if (xlib_diag_tables_alive() != 0) {
    std::fprintf(stderr, "pool_test: phase 2: a table left after host_main_end\n");
    ++failures;
  }

  // Phase 3: the pool works again; the workers must create new states and stay correct.
  const int failures_before_phase3 = failures;
  enqueue(pool, 2000, 4000);
  drain(pool);
  if (xlib_diag_states_alive() != 0 || failures != failures_before_phase3) {
    std::fprintf(stderr, "pool_test: phase 3: states %ld, failures %d (was %d)\n",
                 xlib_diag_states_alive(), failures, failures_before_phase3);
    ++failures;
  }

  // Phase 4: the pool ends at the very end of the program (as with tbb::finalize).
  {
    std::lock_guard<std::mutex> lock(pool.m);
    pool.stop = true;
  }
  pool.cv.notify_all();
  for (auto& w : workers) w.join();

  if (xlib_diag_states_alive() != 0 || xlib_diag_bad_uses() != 0) {
    std::fprintf(stderr, "pool_test: phase 4: states %ld, bad uses %ld\n", xlib_diag_states_alive(),
                 xlib_diag_bad_uses());
    ++failures;
  }
  if (failures == 0) std::puts("pool_test: ok");
  return failures == 0 ? 0 : 1;
}
