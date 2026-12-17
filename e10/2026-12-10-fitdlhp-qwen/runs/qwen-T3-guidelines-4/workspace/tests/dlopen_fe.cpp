// A front end that loads libengine.so with dlopen: it calls the computing layer from std::threads,
// finalizes before unloading (L10), and unloads after the finalization.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <thread>
#include <vector>

using eval_fn = long (*)(long);
using fini_fn = void (*)();

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s LIBENGINE.SO\n", argv[0]);
    return 2;
  }
  void* h = dlopen(argv[1], RTLD_NOW);
  if (h == nullptr) {
    std::fprintf(stderr, "dlopen: %s\n", dlerror());
    return 1;
  }
  auto eval = reinterpret_cast<eval_fn>(dlsym(h, "engine_evaluate"));
  auto fini = reinterpret_cast<fini_fn>(dlsym(h, "engine_shutdown"));
  if (eval == nullptr || fini == nullptr) {
    std::fprintf(stderr, "dlsym failed\n");
    return 1;
  }

  std::atomic<long> next{0};
  std::vector<long> ps(3, 0);
  std::vector<std::thread> ts;
  for (int t = 0; t < 3; ++t)
    ts.emplace_back([t, &next, &ps, eval] {
      long p = 0, x;
      while ((x = next.fetch_add(1, std::memory_order_relaxed)) < 300) p += eval(x);
      ps[t] = p;  // sum of 2x+1 over x = 0..299 = 90000
    });
  for (std::thread& t : ts) t.join();

  long sum = 0;
  for (long p : ps) sum += p;
  fini();
  if (dlclose(h) != 0) std::fprintf(stderr, "dlclose: %s\n", dlerror());
  std::printf("dlopen-fe sum=%ld\n", sum);
  return 0;
}
