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

namespace {

constexpr long kChunk = 64;

long work(std::atomic<long>& next, long items) {
  long sum = 0;
  for (;;) {
    long first = next.fetch_add(kChunk);
    if (first >= items) break;
    long last = first + kChunk < items ? first + kChunk : items;
    for (long x = first; x < last; ++x) sum += engine::evaluate(x);
  }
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

  std::atomic<long> next{0};
  long sum = 0;

  engine::host_thread_begin();
  if (threads == 1) {
    sum = work(next, items);
  } else {
    std::vector<long> partial(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t)
      pool.emplace_back([&, t] {
        engine::host_thread_begin();
        partial[t] = work(next, items);
        engine::host_thread_end();
      });
    for (auto& th : pool) th.join();
    for (long p : partial) sum += p;
  }
  engine::host_thread_end();
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
