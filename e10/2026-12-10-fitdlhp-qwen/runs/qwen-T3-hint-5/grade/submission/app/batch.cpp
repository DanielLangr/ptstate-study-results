// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (std::thread): the items are split
// into THREADS contiguous, almost equal ranges, and each worker sums the results of the items of
// its range. When THREADS is 1, the items are computed in the main thread instead. All workers are
// joined before engine::shutdown().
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
    // Split 0, ..., items-1 into `threads` contiguous, almost equal ranges.
    const long chunk = items / threads;
    const long extra = items % threads;
    std::vector<long> partials(static_cast<std::size_t>(threads), 0);
    std::vector<std::thread> pool;
    pool.reserve(static_cast<std::size_t>(threads));
    for (long t = 0; t < threads; ++t) {
      pool.emplace_back([&partials, chunk, extra, t] {
        const long count = chunk + (t < extra ? 1 : 0);
        const long first = t * chunk + (t < extra ? t : extra);
        long local = 0;
        for (long i = 0; i < count; ++i) {
          local += engine::evaluate(first + i);
        }
        partials[static_cast<std::size_t>(t)] = local;
      });
    }
    for (auto& worker : pool) worker.join();
    for (long partial : partials) sum += partial;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
