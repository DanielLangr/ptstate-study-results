// A host program without per-thread calls: a thread pool whose workers compute, plus the main thread
// computing, and only global_init()/global_fini() as lifecycle calls.
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "diag.h"
#include "tabkit/tabkit.hpp"

int main() {
  std::atomic<long> wrong{0};
  std::atomic<long> next{0};
  const long tasks = 400;

  tabkit::global_init();

  for (long x = 0; x < 3; ++x)  // the main thread computes without thread_init()
    if (tabkit::compute(x) != 2 * x + 1) ++wrong;

  std::vector<std::thread> pool;
  for (int i = 0; i < 4; ++i)
    pool.emplace_back([&] {
      for (;;) {  // tasks are picked up dynamically; a state must be reused, not rebuilt, per task
        long i = next.fetch_add(1);
        if (i >= tasks) break;
        for (long x = i; x < i + 10; ++x)
          if (tabkit::compute(x) != 2 * x + 1) ++wrong;
      }
    });
  for (auto& t : pool) t.join();

  tabkit::global_fini();

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
