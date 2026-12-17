// Thorough test (local only): exercises the scenarios in which the per-thread state fails.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "work/work.hpp"

std::atomic<long> failures{0};

#define CHECK(cond)                    \
  do {                                 \
    if (!(cond)) {                     \
      ++failures;                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    }                                  \
  } while (0)

// Item tasks: tied (the default) and untied, one task per item.
void items(long n) {
  std::atomic<long> wrong{0};
#pragma omp parallel num_threads(8)
#pragma omp single
  for (long i = 0; i < n; ++i) {
#pragma omp task
    {
      if (work::item(i) != work::value_of(i)) ++wrong;
    }
  }
  CHECK(wrong == 0);

  std::atomic<long> wrong_untied{0};
#pragma omp parallel num_threads(8)
#pragma omp single
  for (long i = 0; i < n; ++i) {
#pragma omp task untied
    if (work::item(i) != work::value_of(i)) ++wrong_untied;
  }
  CHECK(wrong_untied == 0);
}

// Partial sums: one unit per thread, in many regions whose teams reuse the workers.
void units_omp() {
  std::atomic<long> wrong{0};
  for (int r = 0; r < 6; ++r) {
    const int threads = 4 - (r % 2) * 2;  // 4, 2, 4, 2, 4, 2: workers are kept and reused
#pragma omp parallel num_threads(threads)
    {
      const long first = 100L * omp_get_thread_num() + 10L * r;
      const long expect = 3 * first + 3;
      if (work::unit(first, 3) != expect) ++wrong;
    }
  }
  CHECK(wrong == 0);
}

// Two units in one thread: the program combines the returned partials; they must not overlap.
void units_twice_per_thread() {
  std::atomic<long> wrong{0};
#pragma omp parallel num_threads(4)
  {
    const long f = 1000L * omp_get_thread_num();
    const long a = work::unit(f, 3);
    const long b = work::unit(f + 3, 3);
    if (a != 3 * f + 3 || b != 3 * (f + 3) + 3 || a + b != 6 * f + 15) ++wrong;
  }
  CHECK(wrong == 0);
}

// std::threads: a fresh thread per unit, as in the programs that never showed the bug.
void units_std() {
  for (int r = 0; r < 4; ++r) {
    std::vector<long> sum(4, 0);
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
      threads.emplace_back([&, i] { sum[i] = work::unit(1000L * (r * 4 + i), 5); });
    for (auto& t : threads) t.join();
    for (int i = 0; i < 4; ++i) {
      const long f = 1000L * (r * 4 + i);
      CHECK(sum[i] == 5 * f + 10);
    }
  }
}

// unit() interleaved with item() on the same threads: the cache and the partial must not disturb each other.
void mixed() {
  std::atomic<long> wrong{0};
#pragma omp parallel num_threads(4)
#pragma omp single
  for (long i = 0; i < 64; ++i) {
#pragma omp task
    {
      if (work::item(i) != work::value_of(i)) ++wrong;
    }
  }
#pragma omp parallel num_threads(4)
  {
    const long first = 50 * omp_get_thread_num();
    if (work::unit(first, 4) != 4 * first + 6) ++wrong;
  }
  CHECK(wrong == 0);
}

int main() {
  items(512);
  units_omp();
  units_twice_per_thread();
  units_std();
  mixed();
  std::printf(failures == 0 ? "all tests passed\n" : "%ld FAILURES\n", failures.load());
  return failures == 0 ? 0 : 1;
}
