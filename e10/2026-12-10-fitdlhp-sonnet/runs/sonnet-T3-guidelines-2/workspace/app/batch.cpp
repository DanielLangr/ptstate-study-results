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
  long nthreads = std::atol(argv[2]);
  if (nthreads < 1) nthreads = 1;

  std::atomic<long> next{0};
  auto work = [&](long& partial) {
    constexpr long chunk = 64;
    for (long b; (b = next.fetch_add(chunk)) < items;) {
      const long e = b + chunk < items ? b + chunk : items;
      for (long x = b; x < e; ++x) partial += engine::evaluate(x);
    }
  };

  long sum = 0;
  if (nthreads == 1) {
    work(sum);
  } else {
    std::vector<long> partial(nthreads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < nthreads; ++t) pool.emplace_back(work, std::ref(partial[t]));
    for (auto& t : pool) t.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
