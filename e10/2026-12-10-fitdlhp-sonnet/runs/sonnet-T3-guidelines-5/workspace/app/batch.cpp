// The batch front end: evaluates the items 0, ..., ITEMS-1 and prints the sum of the results.
//
// Usage: batch ITEMS THREADS
//
// The items are evaluated by a pool of THREADS worker threads (the main thread when THREADS is 1).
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
  long nthreads = std::atol(argv[2]);
  if (nthreads < 1) nthreads = 1;

  std::atomic<long> next{0};
  std::vector<long> partial(static_cast<size_t>(nthreads), 0);
  auto work = [&](size_t id) {
    long s = 0;
    for (long x; (x = next.fetch_add(1)) < items;) s += engine::evaluate(x);
    partial[id] = s;
  };

  if (nthreads == 1) {
    work(0);
  } else {
    std::vector<std::thread> pool;
    for (long i = 0; i < nthreads; ++i) pool.emplace_back(work, static_cast<size_t>(i));
    for (auto& t : pool) t.join();
  }
  engine::shutdown();

  long sum = 0;
  for (long s : partial) sum += s;
  std::printf("sum=%ld\n", sum);
  return 0;
}
