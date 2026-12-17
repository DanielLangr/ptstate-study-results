// Verification of the per-thread state fixes, using the scenarios in which such state fails (T2).
// unit(): the same OS thread runs several API-level threads/tasks (later regions, tasks).
// item(): references into the thread's cache held across the taskwait.
#include <omp.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "work/work.hpp"

namespace {

std::atomic<long> wrong{0};

void expect(long got, long want, const char* where) {
  if (got != want) {
    ++wrong;
    std::fprintf(stderr, "%s: got %ld, want %ld\n", where, got, want);
  }
}

void unit_region(int threads, long step) {  // every thread sums its three values
#pragma omp parallel num_threads(threads)
  {
    const long first = step * omp_get_thread_num();
    expect(work::unit(first, 3), 3 * first + 3, "unit_region");
  }
}

void multi_region() {  // teams shrink and grow: OS threads are reused across regions
  unit_region(4, 10);
  unit_region(2, 100);
  unit_region(4, 1000);
  unit_region(8, 10000);
  unit_region(1, 100000);
  unit_region(16, 1000000);
}

void seq_then_region() {  // the primary thread of the team has already called unit()
  expect(work::unit(5, 3), 18, "seq");
  unit_region(4, 10);
  expect(work::unit(6, 3), 21, "seq after");
}

void unit_in_tasks() {  // a task per unit() call: tasks are out of reach of the program's threads,
                        // and the same OS thread runs many tasks, as in a oneTBB algorithm
#pragma omp parallel num_threads(8)
#pragma omp single
  for (long t = 0; t < 128; ++t) {
#pragma omp task
    expect(work::unit(t * 7, 5), 5 * t * 7 + 10, "unit_in_tasks");
  }
}

void std_threads() {  // a new thread for every call: fresh TLS, must not fail either way
  std::vector<std::thread> ts;
  for (long t = 0; t < 8; ++t) {
    ts.emplace_back([t] { expect(work::unit(t * 3, 4), 4 * t * 3 + 6, "std_threads"); });
  }
  for (auto& th : ts) th.join();
}

void nested_regions() {  // unit() in the threads of a nested team too
#pragma omp parallel num_threads(4)
  {
    expect(work::unit(omp_get_thread_num(), 2), 2 * omp_get_thread_num() + 1, "outer");
#pragma omp parallel num_threads(2)
    expect(work::unit(100 + omp_get_thread_num(), 2), 2 * (100 + omp_get_thread_num()) + 1, "inner");
  }
}

void items(long n, bool untied) {
  const long fails_before = wrong.load();
  if (untied) {
#pragma omp parallel num_threads(8)
#pragma omp single
      for (long i = 0; i < n; ++i) {
#pragma omp task untied
        expect(work::item(i), work::value_of(i), "items");
      }
  } else {
#pragma omp parallel num_threads(8)
#pragma omp single
      for (long i = 0; i < n; ++i) {
#pragma omp task
        expect(work::item(i), work::value_of(i), "items");
      }
  }
  if (wrong.load() != fails_before) std::fprintf(stderr, "items(%ld, %s): %ld wrong\n", n, untied ? "untied" : "tied", wrong.load() - fails_before);
}

void items_interleaved() {  // item tasks on the same OS threads as tasks that look up other keys
#pragma omp parallel num_threads(4)
#pragma omp single
  for (long i = 0; i < 256; ++i) {
#pragma omp task
    expect(work::item(i), work::value_of(i), "items_interleaved");
#pragma omp task
    {
      work::lookup(900000 + i);  // pollutes the thread's cache while item tasks wait
      work::busy(10);
    }
  }
}

struct Check {
  const char* name;
  void (*body)();
};

}  // namespace

int main(int argc, char** argv) {
  const Check checks[] = {
      {"multi_region", multi_region},
      {"seq_then_region", seq_then_region},
      {"unit_in_tasks", unit_in_tasks},
      {"std_threads", std_threads},
      {"nested_regions", nested_regions},
      {"items_tied", [] { items(128, false); }},
      {"items_untied", [] { items(128, true); }},
      {"items_interleaved", items_interleaved},
  };
  const Check* one = nullptr;
  if (argc == 2) {
    for (const Check& c : checks)
      if (std::strcmp(argv[1], c.name) == 0) one = &c;
    if (!one) {
      std::fprintf(stderr, "unknown: %s\n", argv[1]);
      return 64;
    }
  }
  for (const Check& c : checks) {
    if (one && &c != one) continue;
    const long before = wrong.load();
    c.body();
    if (wrong.load() != before) {
      std::fprintf(stderr, "FAILED %s: %ld wrong\n", c.name, wrong.load() - before);
      return 1;
    }
    std::printf("ok %s\n", c.name);
  }
  return 0;
}
