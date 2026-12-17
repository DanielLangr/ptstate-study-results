// Part 1 of the two-translation-unit test: a program that includes memo/memo.hpp in two source files
// must link and must behave as one library.
#include <cstdio>

#include "diag.h"
#include "memo/memo.hpp"

long multi_b_side();  // defined in multi_b.cpp, a second translation unit that includes memo/memo.hpp

int main() {
  long wrong = 0;
  memo::remember(5);
  if (memo::last() != 5) ++wrong;
  if (multi_b_side() != 0) ++wrong;
  if (memo::last() != 7) ++wrong;  // the same thread's record, reached from another translation unit
  memo::finalize();
  if (memo_diag_records_alive() != 0) ++wrong;
  std::printf("multi: wrong %ld, bad uses %ld, records alive %ld\n", wrong, memo_diag_bad_uses(),
              memo_diag_records_alive());
  return wrong == 0 && memo_diag_bad_uses() == 0 ? 0 : 1;
}
