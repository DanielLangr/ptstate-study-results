// An existing-style OpenMP program with the reported bug: every thread of every parallel region,
// including the primary thread which is initialized already, calls thread_init() at the start and
// thread_fini() at the end. With the old library the primary thread leaked a state at every region;
// with this one its state must be reused.
#include <omp.h>

#include <atomic>
#include <cstdio>

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace lib = tabkit;

int main() {
  std::atomic<long> wrong{0};
  lib::global_init();
  lib::thread_init();  // the main thread
  for (long x = 0; x < 3; ++x)
    if (lib::compute(x) != 2 * x + 1) ++wrong;

  // Regions in which the primary thread is re-initialized but not re-finalized: the old library
  // leaked its state at every region.
  for (int r = 0; r < 5; ++r) {
#pragma omp parallel num_threads(4)
    {
      lib::thread_init();  // every thread, including the primary thread which is initialized already
      for (long x = 0; x < 3; ++x)
        if (lib::compute(x) != 2 * x + 1) ++wrong;
      if (omp_get_thread_num() != 0) lib::thread_fini();
    }
  }

  // A region in which the primary thread is also finalized at the end.
#pragma omp parallel num_threads(4)
  {
    lib::thread_init();
    for (long x = 0; x < 3; ++x)
      if (lib::compute(x) != 2 * x + 1) ++wrong;
    lib::thread_fini();  // every thread, including the primary thread
  }

  // thread_fini() must be safe to call when the state does not exist any more.
  lib::thread_fini();
  lib::global_fini();

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 ? 0 : 1;
}
