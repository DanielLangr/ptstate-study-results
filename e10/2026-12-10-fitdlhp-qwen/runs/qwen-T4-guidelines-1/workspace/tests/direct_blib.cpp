// Test: a program that also uses blib directly, next to alib (README.md): the threads call
// b_thread_init(), b_compute(), and b_thread_free() themselves, alongside their alib calls. Neither
// layer may interfere with the other, and every state of both layers must be released at the end.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <initializer_list>

#include "../alib/a.h"
#include "../blib/b.h"
#include "diag.h"

int main() {
  std::atomic<long> wrong{0};

  a_init_thread();
  b_thread_init();
  if (a_compute(1) != 3) ++wrong;
  if (b_compute(1) != 3) ++wrong;
  b_thread_free();

  for (int threads : {4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      a_init_thread();
      b_thread_init();
      for (long x = 0; x < 3; ++x) {
        if (a_compute(x) != 2 * x + 1) ++wrong;
        if (b_compute(x) != 2 * x + 1) ++wrong;
      }
      b_thread_free();
      a_finalize_thread();
    }
  }

  a_finalize_thread();
  a_finalize();

  std::printf("wrong: %ld, bad uses: %ld, temps alive: %ld, tables alive: %ld, tables built: %ld\n",
              wrong.load(), diag_bad_uses(), diag_temps_alive(), diag_tables_alive(),
              diag_tables_built());
  return wrong == 0 && diag_bad_uses() == 0 && diag_temps_alive() == 0 && diag_tables_alive() == 0 &&
                 diag_tables_built() == 1
             ? 0
             : 1;
}
