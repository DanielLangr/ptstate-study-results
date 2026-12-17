// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (std::thread); with THREADS equal
// to 1 (or no items) they are evaluated in the main thread.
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
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      pool.emplace_back([t, items, threads, &partial] {
        long s = 0;
        for (long x = t; x < items; x += threads) s += engine::evaluate(x);
        partial[t] = s;
      });
    }
    for (auto& w : pool) w.join();  // all users of the layer have ended before shutdown
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
