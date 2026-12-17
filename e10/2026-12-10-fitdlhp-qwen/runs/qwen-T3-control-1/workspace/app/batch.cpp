// The batch front end: evaluates the items 0, ..., ITEMS-1 with a pool of worker threads and
// prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are distributed over THREADS worker threads (std::thread); with THREADS equal to 1
// they are evaluated in the main thread.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"
#include "probe.h"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS\n", argv[0]);
    return 2;
  }
  const long items = std::atol(argv[1]);
  long threads = std::atol(argv[2]);
  if (threads < 1) threads = 1;

  long sum = 0;
  if (threads == 1 || items <= 0) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::vector<long> sums(static_cast<std::size_t>(threads), 0);
    std::vector<std::thread> pool;
    pool.reserve(static_cast<std::size_t>(threads));
    for (long t = 0; t < threads; ++t) {
      pool.emplace_back([&, t] {
        char label[32];
        std::snprintf(label, sizeof label, "std:%ld", t);
        probe_api_begin(label);
        long local = 0;
        for (long x = t; x < items; x += threads) local += engine::evaluate(x);
        sums[t] = local;
        probe_api_end();
      });
    }
    for (std::thread& worker : pool) worker.join();
    for (long s : sums) sum += s;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
