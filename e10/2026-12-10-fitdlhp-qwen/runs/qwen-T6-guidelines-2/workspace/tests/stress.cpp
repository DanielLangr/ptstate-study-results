// Regression tests for the reported failures of the per-thread state:
// - item(i) returning the value of another item: a reference into the thread-local cache held across the
//   child tasks and their taskwait (L7);
// - unit(first, count) returning a sum that is too large: the partial sum of one thread or task kept in
//   thread-local storage into the next thread or task on the same OS thread (L7).
// The last two cases are the ones in which the failures were seen (threads reused across parallel regions,
// tasks on a shared worker); the last one is the case that never failed (a new thread for every call).
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "work/work.hpp"

int main() {
  std::atomic<long> bad{0};

  // item() in tasks, several rounds and team sizes.
  for (int threads : {1, 2, 4}) {
    for (int round = 0; round < 4; ++round) {
#pragma omp parallel num_threads(threads)
#pragma omp single
      for (long i = 0; i < 128; ++i) {
#pragma omp task firstprivate(i)
        if (work::item(i + 100000 * round) != work::value_of(i + 100000 * round)) bad++;
      }
    }
  }

  // unit() in the tasks of one region: on this runtime the tasks stay on their OS thread, so the same
  // thread serves many of them, as a worker of a oneTBB pool would.
#pragma omp parallel num_threads(4)
#pragma omp single
    for (long t = 0; t < 512; ++t) {
#pragma omp task firstprivate(t)
      {
        const long first = t * 7;
        if (work::unit(first, 4) != 4 * first + 6) bad++;
      }
    }

  // unit() in every thread of several regions of different sizes: the OS threads are reused across them.
  for (int threads : {4, 1, 8, 2}) {
#pragma omp parallel num_threads(threads)
    {
      const long first = 100 * omp_get_thread_num() + threads;
      if (work::unit(first, 3) != 3 * first + 3) bad++;
    }
  }

  // A new std::thread for every call: each call has its own thread-local data.
  for (int i = 0; i < 16; ++i) {
    std::thread([i, &bad] {
      const long first = 1000 + i;
      if (work::unit(first, 5) != 5 * first + 10) bad++;
    }).join();
  }

  // item() and unit() in the same threads, interleaved.
  std::vector<std::thread> ts;
  for (int t = 0; t < 4; ++t) {
    ts.emplace_back([t, &bad] {
      for (int round = 0; round < 8; ++round) {
        const long i = 1000000 + t * 100 + round;
        if (work::item(i) != work::value_of(i)) bad++;
        if (work::unit(i, 2) != 2 * i + 1) bad++;
      }
    });
  }
  for (auto& t : ts) t.join();

  std::printf("wrong results: %ld\n", bad.load());
  return bad == 0 ? 0 : 1;
}
