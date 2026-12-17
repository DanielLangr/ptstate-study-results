// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads; with THREADS equal to 1 the
// main thread does the work itself.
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
    // One thread: the main thread does the work itself.
    engine::host_thread_begin();
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
    engine::host_thread_end();
  } else {
    // A pool of THREADS worker threads splits the items among itself.
    std::atomic<long> next{0};
    std::atomic<long> total{0};
    auto worker = [&] {
      engine::host_thread_begin();
      for (;;) {
        const long x = next.fetch_add(1, std::memory_order_relaxed);
        if (x >= items) break;
        total.fetch_add(engine::evaluate(x), std::memory_order_relaxed);
      }
      engine::host_thread_end();
    };
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (long i = 0; i < threads; ++i) pool.emplace_back(worker);
    for (std::thread& t : pool) t.join();
    sum = total.load();
  }
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
