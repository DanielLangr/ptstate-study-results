// An OpenMP program with the reported pattern (problem 2): thread_init() in every thread of every
// parallel region, including the primary thread, which main initialized already. With a
// non-idempotent thread_init() a state is lost per region and the memory use grows with every region.
// The program must end with no state and no table alive.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <initializer_list>

#include "diag.h"

#include "tabkit/tabkit.hpp"

namespace lib = tabkit;

int main() {
  std::atomic<long> wrong{0};

  lib::global_init();
  lib::thread_init();
  for (long x = 0; x < 3; ++x)
    if (lib::compute(x) != 2 * x + 1) ++wrong;

  // Every thread of every region, including the primary thread, calls both per-thread functions.
  for (int threads : {4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      lib::thread_init();
      for (long x = 0; x < 3; ++x)
        if (lib::compute(x) != 2 * x + 1) ++wrong;
      lib::thread_fini();
    }
  }

  // The state of the primary thread was released by the last region; a use builds it again.
  for (long x = 0; x < 3; ++x)
    if (lib::compute(x) != 2 * x + 1) ++wrong;

  // Every thread of every region calls thread_init(); the primary thread is finished at the end of main.
  for (int threads : {4, 2, 4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      lib::thread_init();
      for (long x = 0; x < 3; ++x)
        if (lib::compute(x) != 2 * x + 1) ++wrong;
      if (omp_get_thread_num() != 0) lib::thread_fini();
    }
  }

  lib::thread_fini();
  lib::global_fini();

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
