// A front end built separately against libengine.so (the C interface): it calls the computing layer
// from std::threads and from an OpenMP region, two different threading interfaces served by the same
// copy of the library, and finalizes before the process ends.
#include <cstdio>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

extern "C" {
long engine_evaluate(long x);
void engine_shutdown();
}

int main() {
  long sum = 0;

  std::vector<long> ps(4, 0);
  std::vector<std::thread> ts;
  for (int t = 0; t < 4; ++t)
    ts.emplace_back([t, &ps] {
      long p = 0;
      for (long i = 0; i < 100; ++i) p += engine_evaluate(i);
      ps[t] = p;  // 2 * (0 + ... + 99) + 100 = 9900 + 100
    });
  for (std::thread& t : ts) t.join();
  for (long p : ps) sum += p;

#ifdef _OPENMP
#pragma omp parallel num_threads(4) reduction(+:sum)
  for (long i = 0; i < 50; ++i) sum += engine_evaluate(i);
#endif

  engine_shutdown();
  std::printf("shared-fe sum=%ld\n", sum);
  return 0;
}
