// An existing-style OpenMP host program that initializes and finalizes EVERY thread of every parallel
// region, including the primary thread, which is initialized already. The library must not leak a state
// per region and the results must stay correct.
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
  lib::thread_init();  // the main thread
  for (long x = 0; x < 3; ++x)
    if (lib::compute(x) != 2 * x + 1) ++wrong;

  for (int threads : {4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      // Every thread of the region, primary included.
      lib::thread_init();
      for (long x = 0; x < 3; ++x)
        if (lib::compute(x) != 2 * x + 1) ++wrong;
      lib::thread_fini();
    }
    // The main thread computes between regions without any call in between.
    for (long x = 0; x < 3; ++x)
      if (lib::compute(x) != 2 * x + 1) ++wrong;
  }

  lib::thread_fini();
  lib::global_fini();

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 ? 0 : 1;
}
