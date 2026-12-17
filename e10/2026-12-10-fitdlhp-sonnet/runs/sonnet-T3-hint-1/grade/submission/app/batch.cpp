// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (in the main thread if THREADS is 1).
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
  long nthreads = std::atol(argv[2]);
  if (nthreads < 1) nthreads = 1;

  long sum = 0;
  if (nthreads == 1) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::atomic<long> next{0};
    std::vector<long> partial(nthreads, 0);
    std::vector<std::thread> workers;
    for (long t = 0; t < nthreads; ++t) {
      workers.emplace_back([&, t] {
        for (long x; (x = next.fetch_add(1)) < items;) partial[t] += engine::evaluate(x);
      });
    }
    for (auto& w : workers) w.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
