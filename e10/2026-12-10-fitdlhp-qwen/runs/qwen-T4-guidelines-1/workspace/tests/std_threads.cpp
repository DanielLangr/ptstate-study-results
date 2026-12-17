// Test: the reported bug. A program without OpenMP that uses alib from std::threads: every thread calls
// a_init_thread(), computes with a_compute(), and calls a_finalize_thread(); the main thread calls
// a_init_thread() before and a_finalize_thread() and a_finalize() after. The threads start at the same
// time, so they race into the first use of alib.
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "../alib/a.h"
#include "diag.h"

int main() {
  std::atomic<long> wrong{0};
  const int N = 8;

  a_init_thread();
  if (a_compute(1) != 3) ++wrong;

  std::vector<std::thread> ts;
  for (int t = 0; t < N; ++t) {
    ts.emplace_back([&wrong] {
      a_init_thread();
      for (long x = 0; x < 100; ++x)
        if (a_compute(x) != 2 * x + 1) ++wrong;
      // a second API-level thread on the same OS thread
      a_init_thread();
      for (long x = 0; x < 100; ++x)
        if (a_compute(x) != 2 * x + 1) ++wrong;
      a_finalize_thread();
    });
  }
  for (auto& t : ts) t.join();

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
