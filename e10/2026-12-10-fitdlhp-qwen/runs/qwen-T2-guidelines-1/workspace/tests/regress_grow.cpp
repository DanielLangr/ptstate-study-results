// Regression test for the reported leak: a program that calls thread_init() at the start and
// thread_fini() at the end of every thread of every parallel region, including the primary thread, which
// is initialized already. With a non-idempotent thread_init() a state was lost in every region and the
// memory use grew with every region. After every region all states are released again, so the number of
// alive states must stay at 0, and it must be 0 at the end.
#include <omp.h>

#include <atomic>
#include <cstdio>

#include "diag.h"
#include "tabkit/tabkit.hpp"

int main() {
  std::atomic<long> wrong{0};
  const int regions = 100;
  long max_alive = 0;

  tabkit::global_init();
  tabkit::thread_init();
  for (long x = 0; x < 5; ++x)
    if (tabkit::compute(x) != 2 * x + 1) ++wrong;

  for (int r = 0; r < regions; ++r) {
    const int threads = (r % 3 == 0) ? 4 : 2;  // the teams resize: surplus threads end, new ones appear
    tabkit::thread_init();  // the primary thread is initialized already: must be a no-op
#pragma omp parallel num_threads(threads)
    {
      tabkit::thread_init();  // every thread of every region, unconditionally
      for (long x = 0; x < 5; ++x)
        if (tabkit::compute(x) != 2 * x + 1) ++wrong;
      tabkit::thread_fini();
    }
    tabkit::thread_fini();
    max_alive = std::max(max_alive, tabkit_diag_states_alive());
  }

  tabkit::thread_fini();  // no-op
  tabkit::global_fini();

  const long alive = tabkit_diag_states_alive();
  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, max alive after a region: %ld\n",
              wrong.load(), tabkit_diag_bad_uses(), alive, max_alive);
  return wrong.load() == 0 && tabkit_diag_bad_uses() == 0 && alive == 0 && max_alive == 0 ? 0 : 1;
}
