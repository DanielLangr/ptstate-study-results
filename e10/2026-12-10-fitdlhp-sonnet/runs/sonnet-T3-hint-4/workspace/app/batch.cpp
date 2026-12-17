// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (the main thread if THREADS is 1).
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
  const long threads = std::max(1L, std::atol(argv[2]));

  constexpr long kChunk = 64;
  std::atomic<long> next{0};
  auto work = [&](long& out) {
    long part = 0;
    for (long b; (b = next.fetch_add(kChunk)) < items;)
      for (long x = b; x < std::min(items, b + kChunk); ++x) part += engine::evaluate(x);
    out = part;
  };

  std::vector<long> parts(threads, 0);
  if (threads == 1) {
    work(parts[0]);
  } else {
    std::vector<std::thread> pool;
    for (long i = 0; i < threads; ++i) pool.emplace_back(work, std::ref(parts[i]));
    for (auto& t : pool) t.join();
  }
  engine::shutdown();

  long sum = 0;
  for (long p : parts) sum += p;
  std::printf("sum=%ld\n", sum);
  return 0;
}
