// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (or in the main thread when
// THREADS is 1 or less).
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

  auto sum_range = [](long lo, long hi) {
    long sum = 0;
    for (long x = lo; x < hi; ++x) sum += engine::evaluate(x);
    return sum;
  };

  long sum = 0;
  if (threads < 2) {
    sum = sum_range(0, items);
  } else {
    const long workers = threads;
    std::vector<long> partials(workers);
    std::vector<std::thread> pool;
    pool.reserve(workers);
    for (long i = 0; i < workers; ++i) {
      const long lo = items * i / workers;
      const long hi = items * (i + 1) / workers;
      pool.emplace_back([&, i, lo, hi] { partials[i] = sum_range(lo, hi); });
    }
    for (auto& worker : pool) worker.join();
    for (long partial : partials) sum += partial;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
