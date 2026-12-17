// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// With THREADS greater than 1 the items are evaluated by a pool of THREADS worker threads (std::thread),
// split in contiguous chunks; with THREADS equal to 1 they are evaluated in the main thread. Every
// worker brackets its use of the computing layer with
// host_thread_begin() and host_thread_end(); the main thread finalizes it with host_main_end() once the
// workers are joined.
#include <algorithm>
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
  if (threads <= 1 || items <= 0) {
    engine::host_thread_begin();
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
    engine::host_thread_end();
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    const long size = (items + threads - 1) / threads;
    for (long w = 0; w < threads; ++w) {
      const long lo = w * size;
      const long hi = std::min(lo + size, items);
      pool.emplace_back([&, w, lo, hi] {
        engine::host_thread_begin();
        long p = 0;
        for (long x = lo; x < hi; ++x) p += engine::evaluate(x);
        engine::host_thread_end();
        partial[w] = p;
      });
    }
    for (auto& t : pool) t.join();
    for (long p : partial) sum += p;
  }
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
