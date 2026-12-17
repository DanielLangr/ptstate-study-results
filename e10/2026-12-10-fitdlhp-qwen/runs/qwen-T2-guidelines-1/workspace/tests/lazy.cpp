// The library is usable without any initialization call at all: the table and the states are created at
// the first use. Without global_fini() they are then left at process end, which is fine, because they
// are only memory.
#include <atomic>
#include <cstdio>
#include <thread>

#include "diag.h"
#include "tabkit/tabkit.hpp"

int main() {
  std::atomic<long> wrong{0};
  auto work = [&] {
    for (long x = 0; x < 50; ++x)
      if (tabkit::compute(x) != 2 * x + 1) ++wrong;
  };
  std::thread a(work);
  std::thread b(work);
  work();
  a.join();
  b.join();

  std::printf("wrong results: %ld, bad uses: %ld\n", wrong.load(), tabkit_diag_bad_uses());
  return wrong.load() == 0 && tabkit_diag_bad_uses() == 0 ? 0 : 1;
}
