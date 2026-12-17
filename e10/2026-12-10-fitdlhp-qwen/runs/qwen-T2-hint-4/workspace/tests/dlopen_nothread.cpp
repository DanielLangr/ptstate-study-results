// A program without per-thread calls that uses the shared library loaded at run time: it calls
// global_init() through the C interface, compute() from the main thread and from worker threads, and
// global_fini() before dlclose. Usage: dlopen_nothread <path-to-libtabkit.so>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <thread>
#include <vector>

#include "diag.h"

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <libtabkit.so>\n", argv[0]);
    return 2;
  }
  void* h = dlopen(argv[1], RTLD_NOW);
  if (h == nullptr) {
    std::fprintf(stderr, "dlopen: %s\n", dlerror());
    return 2;
  }
  auto* global_init = (void (*)())dlsym(h, "tabkit_global_init");
  auto* global_fini = (void (*)())dlsym(h, "tabkit_global_fini");
  auto* compute = (long (*)(long))dlsym(h, "tabkit_compute");
  if (global_init == nullptr || global_fini == nullptr || compute == nullptr) {
    std::fprintf(stderr, "dlsym: %s\n", dlerror());
    return 2;
  }

  std::atomic<long> wrong{0};
  global_init();
  auto run = [&] {
    for (long x = 0; x < 50; ++x)
      if (compute(x) != 2 * x + 1) ++wrong;
  };
  run();
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) workers.emplace_back(run);
  for (auto& w : workers) w.join();
  global_fini();  // before dlclose
  dlclose(h);

  // The only state still alive is the main thread's own, which the thread destructor releases when
  // the process ends (so with TABKIT_DIAG=1 the summary must show as many states created as
  // destroyed).
  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", wrong.load(),
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return wrong == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 1 &&
             tabkit_diag_tables_alive() == 0
         ? 0
         : 1;
}
