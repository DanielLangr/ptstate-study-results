// A program that makes no per-thread calls: global_init() at the start of main, compute() in main and in
// a pool of long-lived worker threads, global_fini() at the end of main. The pool is like the workers of
// a task-based library: the program cannot place per-thread calls in it, and the workers are reused for
// unrelated batches of work. The middle global_fini() runs while the pool is idle; the pool is used
// again after it, so the workers must transparently re-create their states.
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "diag.h"
#include "tabkit/tabkit.hpp"

namespace {
std::atomic<long> wrong{0};
std::atomic<int> round{0};  // a new round: each worker runs one batch
std::atomic<int> done{0};   // workers that finished the current batch
std::atomic<bool> stop{false};

void job(long x) {
  if (tabkit::compute(x) != 2 * x + 1) ++wrong;
}

void worker() {
  int seen = 0;
  while (!stop.load(std::memory_order_acquire)) {
    const int r = round.load(std::memory_order_acquire);
    if (r != seen) {
      seen = r;
      for (long x = 0; x < 50; ++x) job(x);
      done.fetch_add(1, std::memory_order_release);
    }
  }
}

// Waits until all workers finished the batch of the new round.
void wait_for(int nworkers) {
  while (done.load(std::memory_order_acquire) != nworkers)
    ;
}

}  // namespace

int main() {
  const int nworkers = 8;

  tabkit::global_init();
  for (long x = 0; x < 100; ++x) job(x);

  std::vector<std::thread> pool;
  for (int t = 0; t < nworkers; ++t) pool.emplace_back(worker);

  round.store(1, std::memory_order_release);  // batch 1
  wait_for(nworkers);

  // The pool is idle now; no thread is inside the library. Release everything, then use the pool again.
  tabkit::global_fini();
  if (tabkit_diag_states_alive() != 0 || tabkit_diag_tables_alive() != 0) {
    std::printf("FAIL: states %ld or tables %ld alive after the middle global_fini()\n",
                tabkit_diag_states_alive(), tabkit_diag_tables_alive());
    return 1;
  }

  done.store(0, std::memory_order_relaxed);
  round.store(2, std::memory_order_release);  // batch 2: the workers re-create their states
  wait_for(nworkers);

  stop.store(true, std::memory_order_release);
  for (auto& t : pool) t.join();

  for (long x = 0; x < 100; ++x) job(x);  // main re-creates its state after the middle global_fini()
  tabkit::global_fini();

  const long status = wrong.load();
  std::printf("wrong results: %ld, bad uses: %ld, states alive: %ld, tables alive: %ld\n", status,
              tabkit_diag_bad_uses(), tabkit_diag_states_alive(), tabkit_diag_tables_alive());
  return status == 0 && tabkit_diag_bad_uses() == 0 && tabkit_diag_states_alive() == 0 &&
                 tabkit_diag_tables_alive() == 0
             ? 0
             : 1;
}
