// A program without per-thread calls: global_init() once in main, compute() from threads of any origin
// -- std::thread, an OpenMP region, and a pool whose workers outlive the tasks -- and global_fini() at
// the end of main. No thread_init()/thread_fini() anywhere. Built twice: with the header-only library,
// and (USE_SHARED) against the shared library through its C interface.
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "diag.h"

#if defined(USE_SHARED)
extern "C" {
void tabkit_global_init();
void tabkit_global_fini();
long tabkit_compute(long x);
}
namespace lib {
inline void global_init() { tabkit_global_init(); }
inline void global_fini() { tabkit_global_fini(); }
inline long compute(long x) { return tabkit_compute(x); }
}  // namespace lib
#else
#include "tabkit/tabkit.hpp"
namespace lib = tabkit;
#endif

namespace {

std::atomic<long> wrong{0};

void check(long x) {
  if (lib::compute(x) != 2 * x + 1) ++wrong;
}

// A pool whose workers outlive the tasks and are idle (not inside the library) at the end of main.
struct Pool {
  std::mutex m;
  std::condition_variable wake;  // a task was posted
  std::condition_variable idle;  // the queue is empty and no worker is computing
  std::vector<long> tasks;
  int running = 0;
  bool stop = false;
  std::vector<std::thread> workers;

  explicit Pool(int n) {
    for (int i = 0; i < n; ++i)
      workers.emplace_back([this] {
        for (;;) {
          long x;
          {
            std::unique_lock<std::mutex> lock(m);
            wake.wait(lock, [this] { return stop || !tasks.empty(); });
            if (tasks.empty()) break;
            x = tasks.back();
            tasks.pop_back();
            ++running;
          }
          check(x);
          {
            std::lock_guard<std::mutex> lock(m);
            --running;
          }
          idle.notify_all();
        }
      });
  }

  void post(long x) {
    {
      std::lock_guard<std::mutex> lock(m);
      tasks.push_back(x);
    }
    wake.notify_one();
  }

  // The queue is empty and no worker is inside the library.
  void drain() {
    std::unique_lock<std::mutex> lock(m);
    idle.wait(lock, [this] { return tasks.empty() && running == 0; });
  }

  void stop_pool() {
    {
      std::lock_guard<std::mutex> lock(m);
      stop = true;
    }
    wake.notify_all();
    for (auto& w : workers) w.join();
  }
};

}  // namespace

int main() {
  lib::global_init();

  // The sequential part of main.
  for (long x = 0; x < 3; ++x) check(x);

  // Threads of std::thread that end before main does.
  for (int b = 0; b < 2; ++b) {
    std::vector<std::thread> ts;
    for (int t = 0; t < 3; ++t)
      ts.emplace_back([b] {
        for (long x = 0; x < 3; ++x) check(b * 100 + x);
      });
    for (auto& t : ts) t.join();
  }

#ifdef _OPENMP
  // An OpenMP region, with no per-thread calls in the region.
  {
#pragma omp parallel num_threads(4)
    for (long x = 0; x < 3; ++x) check(omp_get_thread_num() * 1000 + x);
  }
#endif

  // A pool whose workers outlive the tasks.
  Pool pool(4);
  for (long x = 0; x < 16; ++x) pool.post(x);
  pool.drain();

  // The workers are still alive and idle; the precondition of global_fini() holds.
  lib::global_fini();
  pool.stop_pool();

  // The library can be used again after global_fini(): a use builds a new table and a new state.
  for (long x = 0; x < 3; ++x) check(x);
  lib::global_fini();

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
