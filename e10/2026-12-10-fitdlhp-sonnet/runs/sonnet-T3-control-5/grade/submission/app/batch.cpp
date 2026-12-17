// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (in the main thread if THREADS is 1).
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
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

  std::atomic<long> next{0};
  auto work = [&](long& partial) {
    long s = 0;
    for (long x; (x = next.fetch_add(1, std::memory_order_relaxed)) < items;) s += engine::evaluate(x);
    partial = s;
  };

  long sum = 0;
  if (threads == 1) {
    work(sum);
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t) pool.emplace_back(work, std::ref(partial[t]));
    for (auto& th : pool) th.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
