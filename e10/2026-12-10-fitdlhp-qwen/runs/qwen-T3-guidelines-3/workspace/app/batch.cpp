// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (std::thread), each over a contiguous,
// disjoint range; with THREADS equal to 1 the main thread evaluates them. The workers are joined before
// the engine is shut down, which is the precondition of engine::shutdown().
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
  if (items < 0 || threads < 1) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS\n", argv[0]);
    return 2;
  }

  long sum = 0;
  if (threads == 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::vector<std::thread> pool;
    pool.reserve(threads);
    std::vector<long> partial(threads, 0);
    for (long t = 0; t < threads; ++t) {
      const long lo = items * t / threads, hi = items * (t + 1) / threads;  // contiguous, disjoint ranges
      pool.emplace_back([t, lo, hi, &partial] {
        long s = 0;
        for (long x = lo; x < hi; ++x) s += engine::evaluate(x);
        partial[t] = s;
      });
    }
    for (auto& w : pool) w.join();  // no thread is inside the engine here
    for (long s : partial) sum += s;
  }
  engine::shutdown();  // releases the states of the workers and the table of xlib

  std::printf("sum=%ld\n", sum);
  return 0;
}
