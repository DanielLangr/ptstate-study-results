// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (or in the main thread, with
// THREADS equal to 1). The items are split into at most THREADS contiguous, disjoint chunks,
// so no item is evaluated twice.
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
  const long nthreads = std::atol(argv[2]) < 1 ? 1 : std::atol(argv[2]);

  // Chunk i is the items [i * chunk_size, min((i + 1) * chunk_size, items)).
  const long nchunks = items < 1 ? 0 : (nthreads < items ? nthreads : items);
  const long chunk_size = nchunks > 0 ? (items + nchunks - 1) / nchunks : 0;

  std::atomic<long> sum{0};
  auto work = [&](long i) {
    long partial = 0;
    for (long x = i * chunk_size; x < std::min((i + 1) * chunk_size, items); ++x)
      partial += engine::evaluate(x);
    sum.fetch_add(partial, std::memory_order_relaxed);
  };

  // The main thread evaluates chunk 0; one worker each for the other chunks.
  std::vector<std::thread> pool;
  pool.reserve(nchunks > 1 ? (size_t)(nchunks - 1) : 0);
  for (long i = nchunks - 1; i >= 1; --i) pool.emplace_back(work, i);
  if (nchunks > 0) work(0);
  for (std::thread& t : pool) t.join();

  engine::shutdown();

  std::printf("sum=%ld\n", (long)sum.load(std::memory_order_relaxed));
  return 0;
}
