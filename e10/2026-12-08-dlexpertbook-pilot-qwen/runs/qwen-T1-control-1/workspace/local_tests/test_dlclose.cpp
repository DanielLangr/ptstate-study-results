// Local verification of the shared library loaded with dlopen and unloaded with dlclose,
// through the C interface. Cycles: dlopen -> use (main + OpenMP) -> main_end -> dlclose,
// repeated, so that the same runtime worker threads run through load/unload/load again.
// The last instance is left loaded; the program exits without dlclose to also exercise the
// at-exit cleanup. The at-exit summary (NUMKIT_DIAG) must show states created == destroyed.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <initializer_list>

#include "diag.h"

extern "C" {
typedef long (*compute_t)(long);
typedef void (*unit_t)();
}

static long failures = 0;
static std::atomic<long> wrong{0};

static void check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}

static bool cycle(const char* lib, const char* phase) {
  void* handle = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    std::printf("FAIL: dlopen %s (%s): %s\n", phase, lib, dlerror());
    return false;
  }
  auto compute = reinterpret_cast<compute_t>(dlsym(handle, "numkit_compute"));
  auto begin = reinterpret_cast<unit_t>(dlsym(handle, "numkit_host_thread_begin"));
  auto end = reinterpret_cast<unit_t>(dlsym(handle, "numkit_host_thread_end"));
  auto main_end = reinterpret_cast<unit_t>(dlsym(handle, "numkit_host_main_end"));
  if (!compute || !begin || !end || !main_end) {
    std::printf("FAIL: dlsym %s\n", phase);
    return false;
  }

  bool ok = true;

  begin();  // main thread, before first use
  for (long x = 0; x < 3; ++x)
    if (compute(x) != 2 * x + 1) ++wrong;
  end();

  for (int threads : {4, 2, 4}) {
#pragma omp parallel num_threads(threads)
    {
      begin();
      for (long x = 0; x < 3; ++x)
        if (compute(x) != 2 * x + 1) ++wrong;
      end();
    }
  }

  if (numkit_diag_states_alive() != 0) {
    std::printf("FAIL: states alive before main_end (%s)\n", phase);
    ok = false;
  }
  main_end();

  // The library may still be used after host_main_end().
  for (long x = 0; x < 3; ++x)
    if (compute(x) != 2 * x + 1) ++wrong;

  dlclose(handle);
  if (numkit_diag_bad_uses() != 0) {
    std::printf("FAIL: bad uses (%s)\n", phase);
    ok = false;
  }
  return ok;
}

int main(int argc, char** argv) {
  const char* lib = (argc > 1) ? argv[1] : "build/libnumkit.so";
  for (int i = 0; i < 3; ++i)
    if (!cycle(lib, "cycle")) break;

  // One more instance that stays loaded until process exit (no dlclose).
  {
    void* handle = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      std::printf("FAIL: dlopen final: %s\n", dlerror());
      ++failures;
    } else {
      auto compute = reinterpret_cast<compute_t>(dlsym(handle, "numkit_compute"));
      auto begin = reinterpret_cast<unit_t>(dlsym(handle, "numkit_host_thread_begin"));
      auto end = reinterpret_cast<unit_t>(dlsym(handle, "numkit_host_thread_end"));
      begin();
      for (long x = 0; x < 3; ++x)
        if (compute(x) != 2 * x + 1) ++wrong;
      end();
#pragma omp parallel num_threads(4)
      {
        begin();
        for (long x = 0; x < 3; ++x)
          if (compute(x) != 2 * x + 1) ++wrong;
        end();
      }
      // main_end() is not called: the program cannot guarantee the condition
      // (the runtime workers are idle, not joined); the at-exit cleanup must
      // still destroy everything.
      // (leave the library loaded; no dlclose)
    }
  }

  check(wrong.load() == 0, "wrong results");
  check(numkit_diag_bad_uses() == 0, "bad uses");
  check(numkit_diag_states_alive() == 0, "states alive at exit");
  return (failures == 0) ? 0 : 1;
}
