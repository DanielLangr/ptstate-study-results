// The mixed-build test, translation unit compiled with OpenMP.
#include <omp.h>

#include "memo/memo.hpp"

long mixed_omp_side() {
  long wrong = 0;
  if (memo::last() != 1) ++wrong;  // the record that main stored in a translation unit without OpenMP
#pragma omp parallel num_threads(4)
  {
    // The region body also runs on the calling thread, as a member of the team.
    const long id = 10 + omp_get_thread_num();
    memo::remember(id);
    if (memo::last() != id) ++wrong;
  }
  // The region stored in this thread's record; restore the value for the caller.
  memo::remember(1);
  if (memo::last() != 1) ++wrong;
  return wrong;
}
