// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (std::thread) that split the items evenly.
// With THREADS equal to 1 the items are evaluated in the main thread. Each worker calls
// engine::host_thread_begin() before it uses the computing layer and engine::host_thread_end() when it
// is done, and the main thread calls engine::host_main_end() once, after all workers are joined, at the
// end of main.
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
  if (items < 0 || threads < 1) {
    std::fprintf(stderr, "usage: %s ITEMS THREADS (ITEMS >= 0, THREADS >= 1)\n", argv[0]);
    return 2;
  }

  // Evaluates the items [begin, end) and returns the sum of their results. The caller has not yet begun
  // the thread; this function makes the per-thread calls for the thread it runs in.
  auto run_range = [](long begin, long end) {
    engine::host_thread_begin();
    long sum = 0;
    for (long x = begin; x < end; ++x) sum += engine::evaluate(x);
    engine::host_thread_end();
    return sum;
  };

  std::vector<long> partials(threads > 0 ? threads : 1, 0);
  if (threads == 1) {
    partials[0] = run_range(0, items);
  } else {
    std::vector<std::thread> workers;
    workers.reserve(threads);
    const long per = items / threads;
    long first = 0;
    for (long t = 0; t < threads; ++t) {
      const long last = (t == threads - 1) ? items : first + per;
      workers.emplace_back([&, t, first, last] { partials[t] = run_range(first, last); });
      first = last;
    }
    for (auto& w : workers) w.join();
  }

  long sum = 0;
  for (long p : partials) sum += p;

  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
