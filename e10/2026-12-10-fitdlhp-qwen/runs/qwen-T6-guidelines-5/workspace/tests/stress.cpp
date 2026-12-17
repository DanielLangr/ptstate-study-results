// Stress test: exercises the two work kinds in the ways per-thread state fails.
//   - item(): tied and untied tasks, many items, tasks that wait for child tasks (scheduling points).
//   - unit(): repeated parallel regions of different sizes (workers are reused), tasks of a persistent
//             worker pool (the oneTBB condition: threads the program cannot end), and one thread running
//             several units of work.
#include <omp.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "work/work.hpp"

namespace {

std::atomic<long> wrong_items{0}, wrong_sums{0};

void check_sum(long got, long want, const char* what) {
  if (got != want) {
    std::printf("%s: got %ld, want %ld\n", what, got, want);
    ++wrong_sums;
  }
}

void items(bool untied) {
  const long n = 256;
#pragma omp parallel num_threads(8)
  {
#pragma omp single
    for (long i = 0; i < n; ++i) {
      if (untied) {
#pragma omp task untied
        {
          if (work::item(i) != work::value_of(i)) ++wrong_items;
        }
      } else {
#pragma omp task
        {
          if (work::item(i) != work::value_of(i)) ++wrong_items;
        }
      }
    }
  }
}

// A persistent worker pool standing in for the workers of oneTBB: threads the program cannot reach or end,
// reused for unrelated tasks, outliving every unit of work.
struct Pool {
  struct Job {
    long first;
    long count;
  };
  std::mutex m;
  std::condition_variable cv;
  std::deque<Job> jobs;
  bool done = false;
  std::vector<std::thread> workers;

  explicit Pool(int n) {
    workers.reserve(n);
    for (int t = 0; t < n; ++t)
      workers.emplace_back([this] {
        for (;;) {
          Job job;
          {
            std::unique_lock<std::mutex> lock(m);
            cv.wait(lock, [this] { return done || !jobs.empty(); });
            if (jobs.empty()) return;
            job = jobs.front();
            jobs.pop_front();
          }
          check_sum(work::unit(job.first, job.count),
                    job.count * job.first + job.count * (job.count - 1) / 2, "pool task");
        }
      });
  }

  ~Pool() {
    {
      std::lock_guard<std::mutex> lock(m);
      done = true;
    }
    cv.notify_all();
    for (std::thread& w : workers) w.join();
  }

  void push(long first, long count) {
    {
      std::lock_guard<std::mutex> lock(m);
      jobs.push_back({first, count});
    }
    cv.notify_one();
  }
};

void pool_tasks(int rounds) {  // the oneTBB condition, plus several algorithms back to back
  Pool pool(4);
  for (int r = 0; r < rounds; ++r)
    for (long t = 0; t < 64; ++t) pool.push(1000 + 7 * t, 5);
}

void std_threads() {  // a fresh thread per call: must keep working
  const long n = 16;
  std::vector<std::thread> ts;
  ts.reserve(n);
  for (long t = 0; t < n; ++t) ts.emplace_back([t] {
    check_sum(work::unit(100 + t, 3), 300 + 3 * t + 3, "std::thread");
  });
  for (std::thread& t : ts) t.join();
}

void one_thread_two_units() {  // one OS thread runs two units of work, e.g. two regions it is primary of
  check_sum(work::unit(10, 4), 10 + 11 + 12 + 13, "first unit");
  check_sum(work::unit(20, 2), 20 + 21, "second unit");
}

}  // namespace

int main() {
  for (int r = 0; r < 3; ++r) {
    items(false);  // tied tasks: the children run in the parent's thread
    items(true);   // untied tasks: may run in, or resume in, another thread
  }
  // Repeated regions of different sizes: the same pool threads run unit() many times.
  for (int r = 0; r < 2; ++r)
    for (int threads : {4, 2, 4, 8, 1}) {
#pragma omp parallel num_threads(threads)
      {
        const long first = 100 * omp_get_thread_num() + omp_get_num_threads();
        check_sum(work::unit(first, 3), 3 * first + 3, "region");
      }
    }
  std_threads();
  one_thread_two_units();
  pool_tasks(4);
  items(false);  // and items again, in the same process, after all of that

  std::printf("wrong items: %ld, wrong sums: %ld\n", wrong_items.load(), wrong_sums.load());
  return wrong_items == 0 && wrong_sums == 0 ? 0 : 1;
}
