// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS std::threads (in the main thread if THREADS is 1).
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
    constexpr long chunk = 64;
    std::atomic<long> next{0};
    std::vector<long> partial(threads, 0);
    auto work = [&](long id) {
      long s = 0;
      for (long begin; (begin = next.fetch_add(chunk)) < items;) {
        const long end = begin + chunk < items ? begin + chunk : items;
        for (long x = begin; x < end; ++x) s += engine::evaluate(x);
      }
      partial[id] = s;
    };
    std::vector<std::thread> pool;
    for (long i = 0; i < threads; ++i) pool.emplace_back(work, i);
    for (auto& t : pool) t.join();
    for (long s : partial) sum += s;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
