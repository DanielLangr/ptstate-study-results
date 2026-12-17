// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are split into contiguous ranges over a pool of THREADS worker threads; each worker
// sums the results of its range, and the sum of the partials is printed. With THREADS equal to 1
// the items are evaluated in the main thread.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS\n", argv[0]);
    return 2;
  }
  const long items = std::atol(argv[1]);
  long threads = std::atol(argv[2]);
  if (threads < 1) threads = 1;

  long sum = 0;
  if (threads == 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::vector<long> partials(threads);
    const long per = items / threads;      // full share of every worker
    const long rest = items % threads;     // extra items for the first rest workers
    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      const long begin = per * t + (t < rest ? t : rest);
      const long end = per * (t + 1) + (t + 1 < rest ? t + 1 : rest);
      workers.emplace_back([t, begin, end, &partials] {
        long s = 0;
        for (long x = begin; x < end; ++x) s += engine::evaluate(x);
        partials[t] = s;
      });
    }
    for (std::thread& w : workers) w.join();
    for (long p : partials) sum += p;
  }

  engine::shutdown();
  std::printf("sum=%ld\n", sum);
  return 0;
}
