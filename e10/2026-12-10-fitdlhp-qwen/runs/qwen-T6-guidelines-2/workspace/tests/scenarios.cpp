// Test scenarios for per-thread state (guidelines T2 and T3). One source file, no dependencies.
//
// Build:  c++ -std=c++17 -fopenmp -DPTSTATE_TEST_CONFIG='"my_config.hpp"' scenarios.cpp <library> -o scenarios
//         add -DPTSTATE_TEST_TBB and -ltbb for the scenarios with oneTBB and the parallel algorithms
// Run:    ./scenarios --list        names of the scenarios in this build
//         ./scenarios <name>        one scenario per process; exit status 0 = passed
//
// The configuration header describes the library under test (see config_example.hpp). The scenarios follow
// the protocol that the library requires, as a careful program would: thread_begin() and thread_end() at the
// boundaries of every API-level thread (and of every task where threads are out of reach), without
// initializing a thread that is already initialized, and main_end() once at the end of main.
#include PTSTATE_TEST_CONFIG

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif
#ifdef PTSTATE_TEST_TBB
#include <algorithm>
#include <execution>
#include <oneapi/tbb/parallel_for.h>
#endif

namespace {

std::atomic<bool> failed{false};

void use(long i) {
  if (!ptstate_test::use(i)) failed.store(true);
}

// One API-level thread (or task) that uses the library.
struct Scope {
  static int& depth() {
    static thread_local int d = 0;
    return d;
  }
  Scope() {
    if (depth()++ == 0) ptstate_test::thread_begin();
  }
  ~Scope() {
    if (--depth() == 0) ptstate_test::thread_end();
  }
};

void batch(long n = 100) {  // renamed from work(): the library has a namespace work
  Scope scope;
  for (long i = 0; i < n; ++i) use(i);
}

// ---- scenarios that end in main with no thread inside the library ----------------------------------------

#ifdef _OPENMP
// Not inlined on purpose: with Clang and icpx, a parallel region with a num_threads clause fails after
// omp_pause_resource_all(omp_pause_hard) if it is compiled into the function that called the pause, because
// that function keeps using the thread number that it obtained from the runtime before the pause. With Clang,
// the scenario omp_pause also crashes if the library executes a critical construct in both regions; this is a
// defect of the runtime (LLVM issue 154201), not of the library.
[[gnu::noinline]] void omp_region(int threads) {
#pragma omp parallel num_threads(threads)
  batch();
}

void seq_then_omp() {  // the primary thread of the team is already initialized
  Scope scope;
  use(0);
  omp_region(4);
  use(1);
}

void omp_resize() {  // teams shrink and grow: threads end or idle, new ones appear
  omp_region(4);
  omp_region(2);
  omp_region(4);
}

void omp_nested() {
  omp_set_max_active_levels(2);
#pragma omp parallel num_threads(2)
  {
    Scope scope;
    use(0);
#pragma omp parallel num_threads(2)
    batch();
  }
}

void omp_tasks() {  // tasks with scheduling points
#pragma omp parallel num_threads(4)
#pragma omp single
  for (int t = 0; t < 32; ++t) {
#pragma omp task
    {
      Scope scope;
      use(t);
#pragma omp task
      batch(10);
#pragma omp taskwait
      use(t);
    }
  }
}

void omp_pause() {  // the workers are ended between the regions (P4); no OpenMP construct in this function
  omp_region(4);
  omp_pause_resource_all(omp_pause_hard);
  omp_region(4);
}

void std_omp() {  // threads of another API that run parallel regions
  std::vector<std::thread> ts;
  for (int t = 0; t < 3; ++t) ts.emplace_back([] { omp_region(3); });
  for (auto& t : ts) t.join();
}
#endif

void std_batches() {  // threads that end; later threads may get their storage
  for (int b = 0; b < 2; ++b) {
    std::vector<std::thread> ts;
    for (int t = 0; t < 3; ++t) ts.emplace_back([] { batch(); });
    for (auto& t : ts) t.join();
  }
}

void std_async() {
  std::vector<std::future<void>> fs;
  for (int t = 0; t < 4; ++t) fs.push_back(std::async(std::launch::async, [] { batch(); }));
  for (auto& f : fs) f.get();
}

#ifdef PTSTATE_TEST_TBB
void pool_task(long i) {  // long enough for the workers of the pool to take part
  Scope scope;
  use(i);
  std::this_thread::sleep_for(std::chrono::milliseconds(2));
  use(i);
}

void tbb_pool() {  // workers of a pool: out of reach of the program, never end before the process
  oneapi::tbb::parallel_for(0, 128, [](int i) { pool_task(i); });
}

void par_algorithm() {
  std::vector<long> v(128);
  std::for_each(std::execution::par, v.begin(), v.end(), [](long& x) { pool_task(x); });
}
#endif

// ---- exit scenarios: pass = no crash and no wrong result; states may be left --------------------------------

struct Late {  // uses the library from a static destructor, after main
  bool armed = false;
  ~Late() {
    if (armed && !ptstate_test::use(7)) std::_Exit(3);
  }
} late;

void spin() {  // a thread that never stops using the library
  Scope scope;
  for (long i = 0;; ++i) use(i);
}

struct Scenario {
  const char* name;
  void (*body)();
  enum Kind { clean, reuse, late_use, late_use_nofin, exit_running, exit_in_thread } kind;
};

const Scenario scenarios[] = {
#ifdef _OPENMP
    {"seq_then_omp", seq_then_omp, Scenario::clean}, {"omp_resize", omp_resize, Scenario::clean},
    {"omp_nested", omp_nested, Scenario::clean},     {"omp_tasks", omp_tasks, Scenario::clean},
    {"omp_pause", omp_pause, Scenario::clean},       {"std_omp", std_omp, Scenario::clean},
#endif
    {"std_batches", std_batches, Scenario::clean},   {"std_async", std_async, Scenario::clean},
#ifdef PTSTATE_TEST_TBB
    {"tbb_pool", tbb_pool, Scenario::clean},         {"par_algorithm", par_algorithm, Scenario::clean},
#endif
    {"reuse_after_end", std_batches, Scenario::reuse},
    {"late_use", std_batches, Scenario::late_use},
    {"late_use_nofin", std_batches, Scenario::late_use_nofin},
    {"exit_running", nullptr, Scenario::exit_running},
    {"exit_in_thread", nullptr, Scenario::exit_in_thread},
};

bool applicable(const Scenario& s) {
  if (s.kind == Scenario::reuse) return ptstate_test::reusable_after_end;
  if (s.kind == Scenario::late_use || s.kind == Scenario::late_use_nofin) return ptstate_test::usable_after_main;
  return true;
}

int check(const char* name, bool count_states) {
  const long live = count_states ? ptstate_test::live_states() : 0;
  if (failed.load()) {
    std::fprintf(stderr, "%s: FAILED: wrong result or missing state\n", name);
    return 1;
  }
  if (live > 0) {
    std::fprintf(stderr, "%s: FAILED: %ld state(s) not released\n", name, live);
    return 2;
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s --list | <scenario>\n", argv[0]);
    return 64;
  }
  if (std::strcmp(argv[1], "--list") == 0) {
    for (const Scenario& s : scenarios)
      if (applicable(s)) std::puts(s.name);
    return 0;
  }
  for (const Scenario& s : scenarios) {
    if (std::strcmp(argv[1], s.name) != 0) continue;
    if (!applicable(s)) return 77;  // skipped
    ptstate_test::main_begin();
    switch (s.kind) {
      case Scenario::clean:
        s.body();
        ptstate_test::main_end();
        return check(s.name, true);
      case Scenario::reuse:  // the library is used again after its finalization
        s.body();
        ptstate_test::main_end();
        if (int r = check(s.name, true)) return r;
        ptstate_test::main_begin();
        s.body();
        ptstate_test::main_end();
        return check(s.name, true);
      case Scenario::late_use:  // use after main, after the clean-up of the program
        s.body();
        ptstate_test::main_end();
        late.armed = true;
        return check(s.name, false);
      case Scenario::late_use_nofin:  // use after main, without any clean-up
        s.body();
        late.armed = true;
        return check(s.name, false);
      case Scenario::exit_running: {  // threads still use the library while the process exits; no clean-up (P3)
        for (int t = 0; t < 2; ++t) std::thread(spin).detach();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return check(s.name, false);
      }
      case Scenario::exit_in_thread: {  // a thread other than the main one ends the process
        std::thread t([] {
          batch();
          std::exit(failed.load() ? 1 : 0);
        });
        t.join();
        return 1;  // not reached
      }
    }
  }
  std::fprintf(stderr, "unknown scenario: %s\n", argv[1]);
  return 64;
}
