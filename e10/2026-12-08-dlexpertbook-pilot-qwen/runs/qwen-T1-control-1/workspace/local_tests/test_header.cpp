// Local verification of the header-only library against every threading API named in README.md,
// plus the diagnostic counters (created/destroyed must balance; no bad uses).
// The main thread brackets every one of its own uses with begin/end, so at every check point no
// state is expected to be alive.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <future>
#include <pthread.h>
#include <thread>
#include <vector>

#include "diag.h"
#include "numkit/numkit.hpp"

static std::atomic<long> wrong{0};
static long failures = 0;

static void check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}

static bool compute_ok(long x) { return numkit::compute(x) == 2 * x + 1; }

// A thread that never calls host_thread_end: its state must still be destroyed at thread exit.
static void* no_end_thread(void*) {
  numkit::host_thread_begin();
  for (long x = 0; x < 3; ++x)
    if (!compute_ok(x)) ++wrong;
  return nullptr;  // no host_thread_end()
}

// A thread that never calls host_thread_begin either: the library must still work (defensive).
static void* no_begin_thread(void*) {
  for (long x = 0; x < 3; ++x)
    if (!compute_ok(x)) ++wrong;
  return nullptr;  // and no host_thread_end()
}

static void* churn_thread(void* arg) {
  int iters = (int)(long)arg;
  for (int i = 0; i < iters; ++i) {
    numkit::host_thread_begin();
    for (long x = 0; x < 3; ++x)
      if (!compute_ok(x)) ++wrong;
    numkit::host_thread_end();
  }
  return nullptr;
}

int main() {
  numkit::host_thread_begin();  // main thread, before its first use
  for (long x = 0; x < 3; ++x)
    if (!compute_ok(x)) ++wrong;
  numkit::host_thread_end();
  check(numkit_diag_states_alive() == 0, "states alive after main first use");

  // std::thread, properly bracketed.
  {
    std::vector<std::thread> ts;
    for (int i = 0; i < 8; ++i)
      ts.emplace_back([] {
        numkit::host_thread_begin();
        for (long x = 0; x < 3; ++x)
          if (!compute_ok(x)) ++wrong;
        numkit::host_thread_end();
      });
    for (auto& t : ts) t.join();
  }
  check(numkit_diag_states_alive() == 0, "states alive after std::thread joins");

  // std::async.
  {
    auto f1 = std::async(std::launch::async, [] {
      numkit::host_thread_begin();
      for (long x = 0; x < 3; ++x)
        if (!compute_ok(x)) ++wrong;
      numkit::host_thread_end();
    });
    auto f2 = std::async(std::launch::async, [] {
      numkit::host_thread_begin();
      for (long x = 0; x < 3; ++x)
        if (!compute_ok(x)) ++wrong;
      numkit::host_thread_end();
    });
    f1.wait();
    f2.wait();
  }
  check(numkit_diag_states_alive() == 0, "states alive after std::async");

  // POSIX threads, including ones that skip begin/end: their states must be
  // destroyed at thread exit anyway.
  {
    pthread_t p1, p2;
    pthread_create(&p1, nullptr, no_end_thread, nullptr);
    pthread_create(&p2, nullptr, no_begin_thread, nullptr);
    pthread_join(p1, nullptr);
    pthread_join(p2, nullptr);
  }
  check(numkit_diag_states_alive() == 0, "states alive after threads without begin/end");

  // OpenMP: varying team sizes; every thread (including the primary) brackets
  // its use with begin/end.
  for (int threads : {4, 2, 4, 16, 1}) {
#pragma omp parallel num_threads(threads)
    {
      numkit::host_thread_begin();
      for (long x = 0; x < 3; ++x)
        if (!compute_ok(x)) ++wrong;
      numkit::host_thread_end();
    }
  }
  check(numkit_diag_states_alive() == 0, "states alive after omp regions");

  // OpenMP: nested regions; inner threads have begun with the outer region.
#pragma omp parallel num_threads(4)
  {
    numkit::host_thread_begin();
    for (long x = 0; x < 2; ++x)
      if (!compute_ok(x)) ++wrong;
#pragma omp parallel num_threads(3)
    {
      for (long x = 0; x < 2; ++x)
        if (!compute_ok(x)) ++wrong;
    }
    for (long x = 0; x < 2; ++x)
      if (!compute_ok(x)) ++wrong;
    numkit::host_thread_end();
  }
  check(numkit_diag_states_alive() == 0, "states alive after nested omp regions");

  // Churn: concurrent begin/end per iteration, many states created and destroyed.
  {
    std::vector<std::thread> ts;
    for (int i = 0; i < 8; ++i) ts.emplace_back(churn_thread, (void*)(long)200);
    for (auto& t : ts) t.join();
  }
  check(numkit_diag_states_alive() == 0, "states alive after churn");

  numkit::host_main_end();
  check(numkit_diag_states_alive() == 0, "states alive right after host_main_end");

  // The library may still be used after host_main_end().
  numkit::host_thread_begin();
  for (long x = 0; x < 3; ++x)
    if (!compute_ok(x)) ++wrong;
  numkit::host_thread_end();
  {
#pragma omp parallel num_threads(4)
    {
      numkit::host_thread_begin();
      for (long x = 0; x < 3; ++x)
        if (!compute_ok(x)) ++wrong;
      numkit::host_thread_end();
    }
  }
  check(numkit_diag_bad_uses() == 0, "bad uses after host_main_end");
  check(numkit_diag_states_alive() == 0, "states alive after use following host_main_end");

  numkit::host_main_end();

  check(wrong.load() == 0, "wrong results");
  check(numkit_diag_bad_uses() == 0, "bad uses");
  check(numkit_diag_states_alive() == 0, "states alive at end");
  check(numkit_diag_tables_alive() <= 1, "more than one table");

  // The at-exit summary (set NUMKIT_DIAG) must show states created == destroyed;
  // the harness checks that.
  return (failures == 0) ? 0 : 1;
}
