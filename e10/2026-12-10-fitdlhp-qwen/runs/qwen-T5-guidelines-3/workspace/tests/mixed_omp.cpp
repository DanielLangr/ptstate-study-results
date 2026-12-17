// Mixed-build test, source file compiled WITH OpenMP (see mixed_plain.cpp, compiled without). Before the
// fix, the header chose threadprivate here and thread_local in the other translation unit: depending on
// the compiler, the program did not link, or it kept two different records. Now both translation units
// refer to the same thread_local record.
#include <omp.h>

#include <cstdio>

#include "memo/memo.hpp"

extern long mixed_plain_run(long id);

int mixed_main() {
  bool wrong = false;

  memo::remember(1);
  if (memo::last() != 1) wrong = true;
  if (mixed_plain_run(2) != 2) wrong = true;  // the other translation unit, same thread, same record

#pragma omp parallel num_threads(4)
  {
    const long id = 10 + omp_get_thread_num();
    if (mixed_plain_run(id) != id) wrong = true;  // the other translation unit, in the same thread
  }

  // The primary thread ran the body of the region itself (as thread 0), so its record now holds 10.
  if (memo::last() != 10) wrong = true;

  return wrong ? 1 : 0;
}
