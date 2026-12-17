// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (no more than one item per
// worker); with THREADS equal to 1, they are evaluated in the main thread.
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

namespace {

// Sum of the results of the items x = from, ..., to - 1.
long evaluate_range(long from, long to) {
  long sum = 0;
  for (long x = from; x < to; ++x) sum += engine::evaluate(x);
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
  if (threads > items) threads = items;  // no point in more workers than items

  long sum = 0;
  if (threads <= 1) {
    sum = evaluate_range(0, items);
  } else {
    // Splits [0, items) into `threads` contiguous chunks differing by at most one item.
    const long chunk = items / threads;
    const long rem = items % threads;
    std::vector<std::thread> workers;
    std::vector<long> partials(threads, 0);
    for (long t = 0; t < threads; ++t) {
      const long from = t * chunk + (t < rem ? t : rem);
      const long to = (t + 1) * chunk + (t + 1 < rem ? t + 1 : rem);
      workers.emplace_back([t, &partials, from, to] { partials[t] = evaluate_range(from, to); });
    }
    for (std::thread& worker : workers) worker.join();
    for (long partial : partials) sum += partial;
  }
  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
