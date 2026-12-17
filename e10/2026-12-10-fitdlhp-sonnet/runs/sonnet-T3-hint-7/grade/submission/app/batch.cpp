// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS threads; with THREADS equal to 1, in the main thread.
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
  auto work = [&](long& out) {
    long local = 0;
    for (long x; (x = next.fetch_add(1, std::memory_order_relaxed)) < items;) local += engine::evaluate(x);
    out = local;
  };

  std::vector<long> partial(nthreads, 0);
  if (nthreads == 1) {
    work(partial[0]);  // computes in the main thread
  } else {
    std::vector<std::thread> workers;
    for (long t = 0; t < nthreads; ++t) workers.emplace_back(work, std::ref(partial[t]));
    for (auto& w : workers) w.join();
  }
  engine::shutdown();

  long sum = 0;
  for (long p : partial) sum += p;
  std::printf("sum=%ld\n", sum);
  return 0;
}
