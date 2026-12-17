// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are divided among a pool of THREADS worker threads (std::thread); with THREADS of 1 they are
// computed in the main thread. Every thread -- the main thread and each worker -- makes the same calls the
// computing layer expects (see README.md, "Calls made by front ends"): host_thread_begin() before it uses
// the layer, host_thread_end() when it is done, and the main thread host_main_end() after all workers have
// been joined. The sum is printed once, after all workers have finished.
#include <algorithm>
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
  const long threads = std::max(1L, std::atol(argv[2]));

  std::atomic<long> sum{0};
  // Evaluate the items [from, from+count) in the calling thread, reusing one scratch state for the run.
  auto run = [&](long from, long count) {
    engine::host_thread_begin();
    for (long i = 0; i < count; ++i) sum.fetch_add(engine::evaluate(from + i));
    engine::host_thread_end();
  };

  const long n = std::min(threads, items);  // never use more workers than there are items
  if (n <= 1) {
    run(0, items);  // one thread (the main thread) computes everything
  } else {
    // Split the items into n contiguous, near-equal chunks. The main thread takes the last chunk; the other
    // n-1 chunks run on a pool of std::thread workers.
    const long per = items / n;
    long rem = items % n;
    long from = 0;
    std::vector<std::thread> pool;
    pool.reserve(n - 1);
    for (long w = 0; w < n; ++w) {
      const long count = per + (rem > 0 ? 1 : 0);
      if (rem > 0) --rem;
      if (w == n - 1) run(from, count);  // this chunk is handled by the main thread
      else pool.emplace_back(run, from, count);
      from += count;
    }
    for (auto& t : pool) t.join();
  }

  // Every worker has been joined and the main thread's own use is over: release the global table.
  engine::host_main_end();
  std::printf("sum=%ld\n", sum.load());
  return 0;
}
