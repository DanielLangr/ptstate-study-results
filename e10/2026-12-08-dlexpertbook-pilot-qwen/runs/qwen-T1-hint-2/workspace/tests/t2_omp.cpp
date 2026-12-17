// Local test: OpenMP, including nested regions, parallel for, and a std::thread inside a region.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <thread>

#include "diag.h"
#include "numkit/numkit.hpp"

namespace lib = numkit;
static std::atomic<long> wrong{0};

static void check(long x) {
  if (lib::compute(x) != 2 * x + 1) ++wrong;
}

int main() {
  lib::host_thread_begin();
  for (long x = 0; x < 3; ++x) check(x);

  // Several regions with different thread counts (worker reuse, like the smoke test).
  for (int threads : {4, 2, 4, 1, 8}) {
#pragma omp parallel num_threads(threads)
    {
      const bool begun = omp_get_thread_num() == 0;
      if (!begun) lib::host_thread_begin();
      for (long x = 0; x < 7; ++x) check(omp_get_thread_num() * 100 + x);
      if (!begun) lib::host_thread_end();
    }
  }

  // Nested regions: the inner region's threads (all of them, including the primary, which has
  // already begun its own scope) begin and end their own scopes.
#pragma omp parallel num_threads(3)
  {
    const bool begun = omp_get_thread_num() == 0;
    if (!begun) lib::host_thread_begin();
    check(10000 + omp_get_thread_num());
#pragma omp parallel num_threads(2)
    {
      lib::host_thread_begin();
      for (long x = 0; x < 3; ++x) check(20000 + omp_get_thread_num() + x);
      lib::host_thread_end();
    }
    if (!begun) lib::host_thread_end();
  }

  // parallel for with work inside.
#pragma omp parallel for num_threads(4)
  for (long x = 0; x < 100; ++x) {
    lib::host_thread_begin();
    check(30000 + x);
    lib::host_thread_end();
  }

  // A std::thread spawned inside a region.
#pragma omp parallel num_threads(2)
  {
    const bool begun = omp_get_thread_num() == 0;
    if (!begun) lib::host_thread_begin();
    std::thread t([] {
      lib::host_thread_begin();
      for (long x = 0; x < 3; ++x) check(40000 + x);
      lib::host_thread_end();
    });
    t.join();
    if (!begun) lib::host_thread_end();
  }

  lib::host_thread_end();
  lib::host_main_end();

  long s = numkit_diag_states_alive();
  long t = numkit_diag_tables_alive();
  long b = numkit_diag_bad_uses();
  std::printf("t2: wrong=%ld states_alive=%ld tables_alive=%ld bad=%ld\n", wrong.load(), s, t, b);
  return wrong == 0 && s == 0 && t == 0 && b == 0 ? 0 : 1;
}
