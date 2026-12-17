// The batch front end: evaluates the items 0, ..., ITEMS-1 with a pool of THREADS worker threads
// and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

namespace {

// Evaluates the items start, ..., start + count - 1 and stores the sum of the results in *out.
void evaluate_range(long* out, long start, long count) {
  long sum = 0;
  for (long i = 0; i < count; ++i) sum += engine::evaluate(start + i);
  *out = sum;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS\n", argv[0]);
    return 2;
  }
  const long items = std::atol(argv[1]);
  long threads = std::atol(argv[2]);
  if (threads < 1) threads = 1;

  long sum = 0;
  if (threads == 1 || items <= 0) {
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
  } else {
    std::vector<long> partials(threads, 0);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      const long start = (items * t) / threads;
      const long count = (items * (t + 1)) / threads - start;
      pool.emplace_back(evaluate_range, &partials[t], start, count);
    }
    for (std::thread& worker : pool) worker.join();
    for (long partial : partials) sum += partial;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
