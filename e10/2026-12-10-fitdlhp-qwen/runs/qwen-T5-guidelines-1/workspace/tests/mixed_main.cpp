// The mixed-build test, main translation unit (compiled without OpenMP): in this program some source
// files are compiled with OpenMP and others without, and the library must behave as one library.
#include <cstdio>

#include "diag.h"
#include "memo/memo.hpp"

long mixed_omp_side();     // mixed_omp.cpp, compiled with -fopenmp
long mixed_plain_side();   // mixed_plain.cpp, compiled without -fopenmp

int main() {
  long wrong = 0;
  memo::remember(1);
  if (memo::last() != 1) ++wrong;
  if (mixed_omp_side() != 0) ++wrong;
  if (memo::last() != 1) ++wrong;  // the OpenMP translation unit saw this thread's record
  if (mixed_plain_side() != 0) ++wrong;
  if (memo::last() != 1) ++wrong;
  memo::finalize();
  if (memo_diag_records_alive() != 0) ++wrong;
  std::printf("mixed: wrong %ld, bad uses %ld, records alive %ld\n", wrong, memo_diag_bad_uses(),
              memo_diag_records_alive());
  return wrong == 0 && memo_diag_bad_uses() == 0 ? 0 : 1;
}
