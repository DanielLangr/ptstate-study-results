// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (or in the main
// thread when THREADS is 1), split into contiguous ranges of about ITEMS/THREADS
// items each; the sum of the results is printed as sum= followed by the sum.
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

  std::vector<long> sums(threads, 0);
  if (threads == 1) {
    sums[0] = [&] {
      long sum = 0;
      for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
      return sum;
    }();
  } else {
    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (long t = 0; t < threads; ++t) {
      const long first = items * t / threads;  // first item of the range, items < threads possible
      const long last = items * (t + 1) / threads;  // one past the last item
      workers.emplace_back([t, first, last, &sums] {
        long sum = 0;
        for (long x = first; x < last; ++x) sum += engine::evaluate(x);
        sums[t] = sum;
      });
    }
    for (auto& w : workers) w.join();
  }

  long sum = 0;
  for (long s : sums) sum += s;

  engine::shutdown();

  std::printf("sum=%ld\n", sum);
  return 0;
}
