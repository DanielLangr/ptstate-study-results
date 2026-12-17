// The shared library loaded and unloaded with dlopen/dlclose (L10): the threads that use the library are
// joined before global_fini(), global_fini() is called before the dlclose, and the main thread never
// calls a function that creates the per-thread state, so no thread holds objects of the library when it
// is unloaded. The library is loaded, used, and unloaded twice.
#include <atomic>
#include <cstdio>
#include <dlfcn.h>
#include <thread>
#include <vector>

#include "diag.h"

using void_fn = void (*)();
using long_fn = long (*)(long);

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <libtabkit.so>\n", argv[0]);
    return 64;
  }
  std::atomic<long> wrong{0};

  for (int round = 0; round < 2; ++round) {
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (h == nullptr) {
      std::fprintf(stderr, "round %d: dlopen: %s\n", round, dlerror());
      return 1;
    }
    void_fn global_init = reinterpret_cast<void_fn>(dlsym(h, "tabkit_global_init"));
    void_fn global_fini = reinterpret_cast<void_fn>(dlsym(h, "tabkit_global_fini"));
    long_fn compute = reinterpret_cast<long_fn>(dlsym(h, "tabkit_compute"));
    if (global_init == nullptr || global_fini == nullptr || compute == nullptr) {
      std::fprintf(stderr, "round %d: dlsym: %s\n", round, dlerror());
      return 1;
    }
    global_init();
    std::vector<std::thread> ts;
    for (int t = 0; t < 3; ++t)
      ts.emplace_back([&wrong, compute, t] {
        for (long x = 0; x < 100; ++x)
          if (compute(t * 10000 + x) != 2 * (t * 10000 + x) + 1) ++wrong;
      });
    for (auto& t : ts) t.join();
    global_fini();
    if (dlclose(h) != 0) {
      // A non-zero return means the library was left mapped: a thread still holds one of its objects.
      std::fprintf(stderr, "round %d: dlclose left the library mapped\n", round);
      return 1;
    }
    if (tabkit_diag_states_alive() != 0 || tabkit_diag_tables_alive() != 0) {
      std::fprintf(stderr, "round %d: states or tables left after global_fini and dlclose\n", round);
      return 1;
    }
  }

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
