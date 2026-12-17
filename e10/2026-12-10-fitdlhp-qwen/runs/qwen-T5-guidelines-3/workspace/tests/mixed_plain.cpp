// Mixed-build test, source file compiled WITHOUT OpenMP (see mixed_omp.cpp, compiled with). It runs
// std::threads and calls the functions of the other translation unit in its own threads.
#include <cstdlib>
#include <cstdio>
#include <thread>
#include <vector>

#include "diag.h"
#include "memo/memo.hpp"

extern int mixed_main();

// Runs in a std::thread created by this translation unit: the record it uses must be the one the other
// translation unit uses in the same thread.
long mixed_plain_run(long id) {
  memo::remember(id);
  return memo::last();
}

int main() {
  std::vector<std::thread> threads;
  for (long i = 0; i < 3; ++i)
    threads.emplace_back([i] {
      if (memo::last() != 0) std::_Exit(1);  // a new thread has stored nothing yet
      if (mixed_plain_run(100 + i) != 100 + i) std::_Exit(1);
    });
  for (auto& t : threads) t.join();

  const int r = mixed_main();

  std::printf("mixed: bad uses: %ld\n", memo_diag_bad_uses());
  return r || memo_diag_bad_uses() != 0 ? 1 : 0;
}
