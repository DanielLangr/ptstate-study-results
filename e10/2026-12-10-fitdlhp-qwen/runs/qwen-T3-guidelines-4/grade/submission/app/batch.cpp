// The batch front end: evaluates the items 0, ..., ITEMS-1 with a pool of THREADS worker threads and
// prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// With THREADS equal to 1 the items are evaluated one after another in the main thread.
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
  const long threads = std::atol(argv[2]);

  long sum = 0;
  if (threads <= 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::atomic<long> next{0};
    std::vector<long> partials(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t)
      pool.emplace_back([&items, &next, &partials, t] {  // t captured by value: it changes in the loop
        long partial = 0;
        long x;
        while ((x = next.fetch_add(1, std::memory_order_relaxed)) < items) partial += engine::evaluate(x);
        partials[t] = partial;  // written by this thread only; read by main after the join
      });
    for (std::thread& w : pool) w.join();
    for (long p : partials) sum += p;
  }

  // All workers are joined; no other thread is inside the computing layer.
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
