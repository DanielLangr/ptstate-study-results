// A host program that loads the shared-library form of tabkit with dlopen and unloads it with dlclose
// (after global_fini, as the README requires), without per-thread calls except one on the main thread.
#include <atomic>
#include <cstdio>
#include <dlfcn.h>
#include <thread>

#include "diag.h"

typedef void (*voidfn)();
typedef long (*longfn)(long);

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("usage: dlopen_test <libtabkit.so>\n"); return 2; }
  void* h = dlopen(argv[1], RTLD_NOW);
  if (!h) { std::printf("dlopen: %s\n", dlerror()); return 2; }
  auto global_init = (voidfn)dlsym(h, "tabkit_global_init");
  auto global_fini = (voidfn)dlsym(h, "tabkit_global_fini");
  auto thread_init = (voidfn)dlsym(h, "tabkit_thread_init");
  auto thread_fini = (voidfn)dlsym(h, "tabkit_thread_fini");
  auto compute = (longfn)dlsym(h, "tabkit_compute");
  if (!global_init || !global_fini || !thread_init || !thread_fini || !compute) {
    std::printf("dlsym failed\n");
    return 2;
  }

  std::atomic<long> wrong{0};
  global_init();
  thread_init();  // the main thread only
  for (long x = 0; x < 3; ++x)
    if (compute(x) != 2 * x + 1) ++wrong;
  std::thread t([&] {
    for (long x = 0; x < 3; ++x)  // a worker without per-thread calls
      if (compute(x) != 2 * x + 1) ++wrong;
  });
  t.join();
  global_fini();
  if (dlclose(h) != 0) std::printf("dlclose: %s\n", dlerror());

  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
