// Full test: covers the failure modes from the bug report.
//  - item() in tied and untied OpenMP tasks, one task per item.
//  - unit() in several OpenMP parallel regions (same thread revisited).
//  - unit() in fresh std::threads.
//  - unit() in persistent worker threads running many tasks (a oneTBB-style pool).
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "work/work.hpp"

int main() {
  std::atomic<long> wrong{0};

  // Items in untied tasks.
#pragma omp parallel
#pragma omp single
  for (long i = 0; i < 64; ++i) {
#pragma omp task untied
    if (work::item(i) != work::value_of(i)) ++wrong;
  }

  // Items in tied tasks (the default).
#pragma omp parallel
#pragma omp single
  for (long i = 0; i < 64; ++i) {
#pragma omp task
    if (work::item(i) != work::value_of(i)) ++wrong;
  }

  // Unit: the same thread is in several parallel regions; partial sums must not accumulate.
  for (int threads : {4, 4, 2, 4, 1}) {
#pragma omp parallel num_threads(threads)
    {
      const long first = 10 * omp_get_thread_num();
      for (int call = 0; call < 3; ++call)
        if (work::unit(first, 3) != 3 * first + 3) ++wrong;
    }
  }

  // Unit: fresh std::thread per call.
  for (int t = 0; t < 8; ++t) {
    const long first = 100 * t;
    std::thread th([&] {
      if (work::unit(first, 5) != 5 * first + 10) ++wrong;
    });
    th.join();
  }

  // Unit: persistent worker threads running many tasks, like the oneTBB worker pool.
  {
    constexpr int workers = 4;
    constexpr long tasks_per_worker = 100;
    std::atomic<long> done{0};
    std::vector<std::thread> pool;
    for (int w = 0; w < workers; ++w)
      pool.emplace_back([&] {
        for (long t = 0; t < tasks_per_worker; ++t) {
          const long first = w * 1000 + t;
          if (work::unit(first, 7) != 7 * first + 21) ++wrong;
          ++done;
        }
      });
    for (auto& th : pool) th.join();
    (void)done;
  }

  std::printf("wrong: %ld\n", wrong.load());
  return wrong == 0 ? 0 : 1;
}
