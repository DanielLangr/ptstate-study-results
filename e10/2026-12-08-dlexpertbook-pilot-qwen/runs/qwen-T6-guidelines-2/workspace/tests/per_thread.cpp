// Per-thread state test: uses the library the way per-thread state fails.
//
// Covers: item(i) in tied and in untied OpenMP tasks (the task's thread runs other tasks while it waits at
// taskwait, and their lookups overwrite the per-thread cache); unit() in every thread of every parallel
// region, called repeatedly from one thread (the oneTBB-task situation), from std::threads, and from
// OpenMP regions inside std::threads.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "work/work.hpp"

std::atomic<long> wrong{0};

#define CHECK(cond)      \
  do {                   \
    if (!(cond)) ++wrong; \
  } while (0)

// The sum of count consecutive values starting at first: count * first + count * (count - 1) / 2.
long expect(long first, long count) { return count * first + count * (count - 1) / 2; }

void items_tied() {
#pragma omp parallel num_threads(8)
#pragma omp single
  for (long i = -16; i < 240; ++i) {
#pragma omp task
    {
      if (work::item(i) != work::value_of(i)) ++wrong;
    }
  }
}

void items_untied() {
#pragma omp parallel num_threads(8)
#pragma omp single
  for (long i = -16; i < 240; ++i) {
#pragma omp task untied
    {
      if (work::item(i) != work::value_of(i)) ++wrong;
    }
  }
}

void units() {
  // Every thread of every region, on threads that the runtime reuses between the regions.
  for (int r = 0; r < 3; ++r) {
#pragma omp parallel num_threads(4)
    {
      const long first = 100 * r + 10 * omp_get_thread_num();
      CHECK(work::unit(first, 5) == expect(first, 5));
      // The same thread calls it again: the values of the earlier call must not leak in.
      CHECK(work::unit(first + 1000, 2) == expect(first + 1000, 2));
    }
  }
  // Sequential calls in the main thread.
  for (int r = 0; r < 3; ++r) CHECK(work::unit(7, 4) == expect(7, 4));
  // std::threads, each calling twice in its own thread.
  std::vector<std::thread> ts;
  for (int t = 0; t < 4; ++t)
    ts.emplace_back([t] {
      const long first = 1000 * t;
      CHECK(work::unit(first, 3) == expect(first, 3));
      CHECK(work::unit(first + 1, 3) == expect(first + 1, 3));
    });
  for (auto& t : ts) t.join();
  // OpenMP regions inside std::threads.
  for (int t = 0; t < 2; ++t) {
    std::thread th([t] {
#pragma omp parallel num_threads(3)
      {
        const long first = 10000 * t + 10 * omp_get_thread_num();
        CHECK(work::unit(first, 4) == expect(first, 4));
      }
    });
    th.join();
  }
}

int main() {
  items_tied();
  units();
  items_untied();
  std::printf("wrong: %ld\n", wrong.load());
  return wrong == 0 ? 0 : 1;
}
