// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are split among THREADS worker threads; with THREADS equal to 1 the main thread
// computes.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

namespace {

// The sum of the results of the items start, ..., end - 1.
long range_sum(long start, long end) {
  long sum = 0;
  for (long x = start; x < end; ++x) sum += engine::evaluate(x);
  return sum;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS\n", argv[0]);
    return 2;
  }
  const long items = std::atol(argv[1]);
  const long threads = std::atol(argv[2]);

  long sum = 0;
  if (threads <= 1 || items <= 0) {
    sum = range_sum(0, items);
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      const long start = (items * t) / threads;
      const long end = (items * (t + 1)) / threads;
      workers.emplace_back([&partial, t, start, end] { partial[t] = range_sum(start, end); });
    }
    for (auto& w : workers) w.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
