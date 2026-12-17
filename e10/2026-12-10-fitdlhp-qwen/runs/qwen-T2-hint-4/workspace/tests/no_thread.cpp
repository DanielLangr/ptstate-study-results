// A program without per-thread calls: it calls global_init() once, compute() from the main thread,
// from a small pool of long-lived threads, and from short-lived threads, and global_fini() at the
// end. It never calls thread_init() or thread_fini(), and nothing must grow with the work.
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace lib = tabkit;

int main() {
  std::atomic<long> wrong{0};
  lib::global_init();

  auto run = [&] {
    for (long x = 0; x < 100; ++x)
      if (lib::compute(x) != 2 * x + 1) ++wrong;
  };

  // The main thread, without thread_init().
  run();
  run();

  // A pool of four long-lived threads: each does many jobs, so a fresh state per job would grow the
  // memory with every job.
  {
    std::vector<std::thread> pool;
    for (int i = 0; i < 4; ++i)
      pool.emplace_back([&] {
        for (int j = 0; j < 20; ++j) run();
      });
    for (auto& t : pool) t.join();
  }

  // A burst of short-lived threads: their states must be released when the threads end, so that a
  // program that repeatedly spawns and joins threads does not leak either.
  for (int i = 0; i < 4; ++i) {
    std::vector<std::thread> burst;
    for (int j = 0; j < 4; ++j) burst.emplace_back(run);
    for (auto& t : burst) t.join();
  }

  // The main thread computes again after the pool: its state must still be there.
  run();

  lib::global_fini();

  // The only state still alive is the main thread's own, which the thread destructor releases when
  // the process ends (so with TABKIT_DIAG=1 the summary must show as many states created as
  // destroyed).
  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 1 &&
             tabkit_diag_tables_alive() == 0
         ? 0
         : 1;
}
