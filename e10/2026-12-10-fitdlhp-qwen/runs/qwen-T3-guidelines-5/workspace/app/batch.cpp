// The batch front end: evaluates the items 0, ..., ITEMS-1 with a pool of THREADS worker threads
// and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
#include <atomic>
#include <cstddef>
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

  // A pool of worker threads: every worker takes the next item from a shared counter until all the
  // items are taken, and accumulates the results it computed in its own variable.
  std::atomic<long> next{0};
  const std::size_t n = static_cast<std::size_t>(threads);
  std::vector<long> partial(n, 0);
  std::vector<std::thread> pool;
  pool.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    pool.emplace_back([&, i] {
      long my = 0;
      while (true) {
        const long x = next.fetch_add(1, std::memory_order_relaxed);
        if (x >= items) break;
        my += engine::evaluate(x);
      }
      partial[i] = my;
    });
  }
  for (auto& t : pool) t.join();  // every worker has left the computing layer before shutdown()

  long sum = 0;
  for (const long p : partial) sum += p;
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
