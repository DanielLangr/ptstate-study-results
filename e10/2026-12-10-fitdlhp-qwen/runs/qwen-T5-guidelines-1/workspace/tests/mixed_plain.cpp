// The mixed-build test, translation unit compiled without OpenMP.
#include <thread>

#include "memo/memo.hpp"

long mixed_plain_side() {
  long wrong = 0;
  std::thread t([&wrong] {
    if (memo::last() != 0) ++wrong;  // a new thread has a record of its own
    memo::remember(33);
    if (memo::last() != 33) ++wrong;
  });
  t.join();
  return wrong;
}
