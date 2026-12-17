// Multi-TU test: two source files (this one and multitu2.cpp) both include memo/memo.hpp. Before the
// fix, the header defined the static data member of detail::Holder in every translation unit and the
// program did not link. Now every translation unit refers to the same single record per thread.
#include <omp.h>

#include <cstdio>
#include <thread>
#include <vector>

#include "diag.h"
#include "memo/memo.hpp"

extern void multitu_run_2(long i, bool* wrong);

int main() {
  bool wrong = false;

  memo::remember(1);
  if (memo::last() != 1) wrong = true;

#pragma omp parallel num_threads(4)
  {
    const long id = 10 + omp_get_thread_num();
    multitu_run_2(id, &wrong);  // the other translation unit, in the same thread
  }

  std::vector<std::thread> threads;
  for (long i = 0; i < 3; ++i)
    threads.emplace_back([i, &wrong] {
      if (memo::last() != 0) wrong = true;  // a new thread has stored nothing yet
      multitu_run_2(100 + i, &wrong);  // the other translation unit, in the same thread
    });
  for (auto& t : threads) t.join();

  std::printf("multitu: wrong results: %d, bad uses: %ld\n", wrong, memo_diag_bad_uses());
  return wrong || memo_diag_bad_uses() != 0 ? 1 : 0;
}
