// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS threads (in the main thread if THREADS is 1).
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
  long threads = std::atol(argv[2]);
  if (threads < 1) threads = 1;

  engine::host_thread_begin();
  long sum = 0;
  if (threads == 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::atomic<long> next{0};
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t)
      pool.emplace_back([&, t] {
        engine::host_thread_begin();
        long s = 0;
        for (long x; (x = next.fetch_add(1)) < items;) s += engine::evaluate(x);
        partial[t] = s;
        engine::host_thread_end();
      });
    for (auto& th : pool) th.join();
    for (long s : partial) sum += s;
  }
  engine::host_thread_end();
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
