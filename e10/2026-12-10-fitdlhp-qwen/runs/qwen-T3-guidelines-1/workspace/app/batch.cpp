// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (std::thread); with THREADS equal to 1
// they are evaluated in the main thread. Every item is evaluated exactly once, by one thread; the
// threads add up the results of their own items and the main thread adds the partial sums.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

namespace {

// Evaluates the items x, x + stride, x + 2 * stride, ... that are below items and returns the sum of
// the results. The arguments of the threads of one pool are different, so no synchronization is
// needed between them.
long evaluate_stride(long x, long stride, long items) {
  long sum = 0;
  for (; x < items; x += stride) sum += engine::evaluate(x);
  return sum;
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
  if (threads == 1) {
    sum = evaluate_stride(0, 1, items);
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (long t = 0; t < threads; ++t)
      workers.emplace_back([t, threads, items, &partial] {
        partial[t] = evaluate_stride(t, threads, items);
      });
    for (auto& w : workers) w.join();
    for (long p : partial) sum += p;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
