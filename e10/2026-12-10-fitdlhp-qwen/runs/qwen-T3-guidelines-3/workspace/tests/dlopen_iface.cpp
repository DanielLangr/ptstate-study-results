// Uses the engine as a shared library loaded with dlopen: evaluate() from several threads,
// engine_shutdown() before dlclose (L10), then the same again in a second load.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <thread>
#include <vector>

#include "diag.h"

using evaluate_fn = long (*)(long);
using shutdown_fn = void (*)();

static void round(const char* path) {
  void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (h == nullptr) {
    std::fprintf(stderr, "dlopen: %s\n", dlerror());
    std::exit(1);
  }
  auto evaluate = reinterpret_cast<evaluate_fn>(dlsym(h, "engine_evaluate"));
  auto shutdown = reinterpret_cast<shutdown_fn>(dlsym(h, "engine_shutdown"));
  assert(evaluate != nullptr && shutdown != nullptr);

  long sum = 0;
  {
    std::vector<std::thread> pool(4);
    std::vector<long> partial(4, 0);
    for (long t = 0; t < 4; ++t) pool[(size_t)t] = std::thread([t, &partial, evaluate] {
      for (long x = 1000 * t; x < 1000 * (t + 1); ++x) partial[(size_t)t] += evaluate(x);
    });
    for (auto& w : pool) w.join();
    for (long p : partial) sum += p;
  }
  assert(sum == 4000L * 4000);  // the sum of 2 * x + 1 over x = 0, ..., 3999
  assert(xlib_diag_bad_uses() == 0);
  shutdown();  // finalize before unloading (L10)
  assert(xlib_diag_states_alive() == 0 && xlib_diag_tables_alive() == 0);
  dlclose(h);
}

int main() {
  round("build/libengine.so");
  round("build/libengine.so");  // a second load starts fresh
  std::puts("dlopen_iface: ok");
}
