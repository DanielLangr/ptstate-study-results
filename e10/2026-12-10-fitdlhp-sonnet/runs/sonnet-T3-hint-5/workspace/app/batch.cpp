// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// THREADS worker threads take chunks of items; with THREADS equal to 1 the main thread computes.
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

  constexpr long kChunk = 64;
  std::atomic<long> next{0};
  auto work = [&]() {
    long local = 0;
    for (;;) {
      const long begin = next.fetch_add(kChunk);
      if (begin >= items) break;
      const long end = begin + kChunk < items ? begin + kChunk : items;
      for (long x = begin; x < end; ++x) local += engine::evaluate(x);
    }
    return local;
  };

  long sum = 0;
  if (threads == 1) {
    sum = work();
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t) pool.emplace_back([&, t] { partial[t] = work(); });
    for (auto& th : pool) th.join();
    for (long v : partial) sum += v;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
