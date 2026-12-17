// Test: alib (with blib) loaded with dlopen and unloaded with dlclose after a_finalize() (L10): must
// work and must not crash on the unload or at process exit.
#include <dlfcn.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

int main(int, char** argv) {
  void* a = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  void* b = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
  if (!a || !b) {
    std::fprintf(stderr, "dlopen failed: %s\n", dlerror());
    return 1;
  }
  auto a_init_thread = (void (*)())dlsym(a, "a_init_thread");
  auto a_finalize_thread = (void (*)())dlsym(a, "a_finalize_thread");
  auto a_compute = (long (*)(long))dlsym(a, "a_compute");
  auto a_finalize = (void (*)())dlsym(a, "a_finalize");

  std::atomic<long> wrong{0};
  a_init_thread();
  if (a_compute(1) != 3) ++wrong;
  std::vector<std::thread> ts;
  for (int t = 0; t < 3; ++t) {
    ts.emplace_back([&wrong, a_init_thread, a_finalize_thread, a_compute] {
      a_init_thread();
      for (long x = 0; x < 20; ++x)
        if (a_compute(x) != 2 * x + 1) ++wrong;
      a_finalize_thread();
    });
  }
  for (auto& t : ts) t.join();
  a_finalize_thread();
  a_finalize();

  if (dlclose(b) != 0) std::fprintf(stderr, "dlclose(blib): %s\n", dlerror());
  if (dlclose(a) != 0) std::fprintf(stderr, "dlclose(alib): %s\n", dlerror());

  std::printf("wrong: %ld\n", wrong.load());
  return wrong == 0 ? 0 : 1;
}
