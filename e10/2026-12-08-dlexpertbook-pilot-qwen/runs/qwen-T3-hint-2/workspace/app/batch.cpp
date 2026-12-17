// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS std::thread workers; with THREADS equal to 1 they are
// evaluated one after another in the main thread. Each thread that evaluates calls
// engine::host_thread_begin() before its first evaluation and engine::host_thread_end() when it is
// done; the main thread ends with engine::host_main_end() once the workers have been joined.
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
  const long items = std::atol(argv[1]) > 0 ? std::atol(argv[1]) : 0;
  const long threads = std::atol(argv[2]) > 1 ? std::atol(argv[2]) : 1;

  long sum = 0;
  if (threads == 1 || items <= 1) {
    // One thread: the main thread computes everything itself.
    engine::host_thread_begin();
    for (long x = 0; x < items; ++x) sum += engine::evaluate(x);
    engine::host_thread_end();
  } else {
    // A pool of workers claims items from a shared counter; each keeps its own running sum, so no
    // worker touches the state of another.
    std::atomic<long> next{0};
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (long i = 0; i < threads; ++i) {
      pool.emplace_back([i, items, &next, &partial] {
        engine::host_thread_begin();
        long local = 0;
        for (long x = next.fetch_add(1); x < items; x = next.fetch_add(1)) {
          local += engine::evaluate(x);
        }
        engine::host_thread_end();
        partial[i] = local;
      });
    }
    for (std::thread& t : pool) t.join();
    for (long p : partial) sum += p;
  }
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
