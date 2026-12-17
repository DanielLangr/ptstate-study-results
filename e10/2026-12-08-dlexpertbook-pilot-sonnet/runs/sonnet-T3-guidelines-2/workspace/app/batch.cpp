// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// THREADS worker threads take the items from a shared counter; with one thread the main thread computes.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "engine.hpp"

namespace {

long work(std::atomic<long>& next, long items) {
  long sum = 0;
  engine::host_thread_begin();
  for (long x; (x = next.fetch_add(1)) < items;) sum += engine::evaluate(x);
  engine::host_thread_end();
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

  std::atomic<long> next{0};
  long sum = 0;
  if (threads <= 1) {
    sum = work(next, items);
  } else {
    std::vector<long> part(threads, 0);
    std::vector<std::thread> pool;
    for (long t = 0; t < threads; ++t) pool.emplace_back([&, t] { part[t] = work(next, items); });
    for (auto& th : pool) th.join();
    for (long v : part) sum += v;
  }
  engine::host_main_end();

  std::printf("sum=%ld\n", sum);
  return 0;
}
