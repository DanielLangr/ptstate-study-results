// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// With THREADS greater than 1, the items are split into THREADS contiguous ranges, one per worker
// thread (std::thread); each worker evaluates its range and reports a partial sum, and the main
// thread adds the partial sums. With THREADS equal to 1 the items are evaluated in the main thread.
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
  const long threads = std::atol(argv[2]);

  long sum = 0;
  if (threads <= 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    // Range [0, items) is partitioned into `threads` contiguous chunks; chunk t is [lo, hi).
    // partial[t] is written only by worker t and read after the join, so it needs no lock of its own.
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      const long lo = (items * t) / threads;
      const long hi = (items * (t + 1)) / threads;
      pool.emplace_back([&, t, lo, hi] {
        long s = 0;
        for (long x = lo; x < hi; ++x) s += engine::evaluate(x);
        partial[t] = s;
      });
    }
    for (std::thread& w : pool) w.join();
    for (long s : partial) sum += s;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
