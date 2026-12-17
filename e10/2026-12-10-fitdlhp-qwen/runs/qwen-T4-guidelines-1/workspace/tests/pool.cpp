// Test: workers of a pool that the program cannot reach and that do not end before the process exits
// (oneTBB/parallel-algorithm case, simulated with std::threads): the program only submits tasks. The
// protocol is followed per task (P1): a_init_thread()/a_finalize_thread() at the boundaries of every
// task. All states must be released and the results must be correct when the program ends.
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "../alib/a.h"
#include "diag.h"

namespace {
std::mutex m;
std::condition_variable cv;
std::deque<std::function<void()>> tasks;
bool stop = false;

void worker() {
  for (;;) {
    std::function<void()> task;
    {
      std::unique_lock<std::mutex> lock(m);
      cv.wait(lock, [&] { return stop || !tasks.empty(); });
      if (stop && tasks.empty()) return;
      task = std::move(tasks.front());
      tasks.pop_front();
    }
    a_init_thread();  // every task, where the threads are out of reach
    task();
    a_finalize_thread();
  }
}
}  // namespace

int main() {
  std::atomic<long> wrong{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < 4; ++t) pool.emplace_back(worker);

  for (int i = 0; i < 64; ++i) {
    long x = i;
    std::lock_guard<std::mutex> lock(m);
    tasks.push_back([&wrong, x] {
      for (long y = 0; y < 5; ++y)
        if (a_compute(x + y) != 2 * (x + y) + 1) ++wrong;
    });
  }
  cv.notify_all();

  {
    std::lock_guard<std::mutex> lock(m);
    stop = true;
  }
  cv.notify_all();
  for (auto& t : pool) t.join();

  a_finalize();  // the workers are joined; the states they left in the pool are released here

  std::printf("wrong: %ld, bad uses: %ld, temps alive: %ld, tables alive: %ld, tables built: %ld\n",
              wrong.load(), diag_bad_uses(), diag_temps_alive(), diag_tables_alive(),
              diag_tables_built());
  return wrong == 0 && diag_bad_uses() == 0 && diag_temps_alive() == 0 && diag_tables_alive() == 0 &&
                 diag_tables_built() == 1
             ? 0
             : 1;
}
