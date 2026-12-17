// Part 2 of the two-translation-unit test: a second translation unit that includes memo/memo.hpp.
#include <thread>

#include "memo/memo.hpp"

long multi_b_side() {
  long wrong = 0;
  memo::remember(7);  // the record of the calling thread, from a different translation unit
  if (memo::last() != 7) ++wrong;
  std::thread t([&wrong] {
    if (memo::last() != 0) ++wrong;  // a new thread has a record of its own
    memo::remember(42);
    if (memo::last() != 42) ++wrong;
  });
  t.join();
  return wrong;
}
