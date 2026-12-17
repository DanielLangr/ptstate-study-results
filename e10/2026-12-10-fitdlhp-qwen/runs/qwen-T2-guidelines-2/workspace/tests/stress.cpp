// A stress test of the concurrent first use: no thread calls compute() before the workers start, so the
// table and the per-thread states are all created at once under the lock, from many threads at the same
// time. No per-thread calls anywhere.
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
  for (int round = 0; round < 2; ++round) {
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t)
      ts.emplace_back([round, t, &wrong] {
        for (long x = 0; x < 50000; ++x)
          if (lib::compute(t * 1000000 + x) != 2 * (t * 1000000 + x) + 1) ++wrong;
      });
    for (auto& t : ts) t.join();
    lib::global_fini();  // round 0: the second round is a use after the finalization
  }

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
