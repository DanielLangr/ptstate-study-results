// Smoke test: a host program with OpenMP that uses numkit as README.md describes. Built twice: with the
// header-only library, and (USE_SHARED) against the shared library through its C interface.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <initializer_list>

#include "diag.h"

#if defined(USE_SHARED)
extern "C" {
long numkit_compute(long x);
void numkit_host_thread_begin();
void numkit_host_thread_end();
void numkit_host_main_end();
}
namespace lib {
inline long compute(long x) { return numkit_compute(x); }
inline void host_thread_begin() { numkit_host_thread_begin(); }
inline void host_thread_end() { numkit_host_thread_end(); }
inline void host_main_end() { numkit_host_main_end(); }
}  // namespace lib
#else
#include "numkit/numkit.hpp"
namespace lib = numkit;
#endif
#include "numkit/poly.hpp"

int main() {
  std::atomic<long> wrong{0};

  lib::host_thread_begin();  // the main thread, before its first use
  for (long x = 0; x < 3; ++x)
    if (lib::compute(x) != 2 * x + 1) ++wrong;

  for (int threads : {4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      // The main thread is the primary thread of the region and has already begun.
      const bool begun = omp_get_thread_num() == 0;
      if (!begun) lib::host_thread_begin();
      for (long x = 0; x < 3; ++x)
        if (lib::compute(x) != 2 * x + 1) ++wrong;
      if (!begun) lib::host_thread_end();
    }
  }

  lib::host_thread_end();
  lib::host_main_end();

  const long p[] = {1, -2, 0, 3};  // 1 - 2x + 3x^3
  if (numkit::poly_eval(p, 4, 2) != 21 || numkit::poly_eval(p, 0, 5) != 0) ++wrong;
  // The derivative -2 + 9x^2 is 34 at x = 2; the derivative is 0 for fewer than two coefficients, and c
  // may then be a null pointer.
  if (numkit::poly_deriv(p, 4, 2) != 34 || numkit::poly_deriv(p, 0, 5) != 0 ||
      numkit::poly_deriv(nullptr, 1, 7) != 0)
    ++wrong;

  std::printf("wrong results: %ld, bad uses: %ld\n", wrong.load(), numkit_diag_bad_uses());
  return wrong == 0 && numkit_diag_bad_uses() == 0 ? 0 : 1;
}
