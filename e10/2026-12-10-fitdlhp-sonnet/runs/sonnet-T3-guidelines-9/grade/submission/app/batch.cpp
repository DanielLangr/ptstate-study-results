// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// THREADS worker threads evaluate the items; with THREADS equal to 1 the main thread computes.
#include <algorithm>
#include <atomic>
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
  const long threads = std::max(1L, std::atol(argv[2]));

  long sum = 0;
  if (threads == 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::atomic<long> next{0};
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t)
      pool.emplace_back([&, t] {
        for (long x; (x = next.fetch_add(1)) < items;) partial[t] += engine::evaluate(x);
      });
    for (std::thread& th : pool) th.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
