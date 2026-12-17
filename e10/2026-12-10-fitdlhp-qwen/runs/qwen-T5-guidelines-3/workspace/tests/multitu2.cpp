// Second translation unit of the multi-TU test: it includes the header again and uses the record of the
// calling thread, which must be the same record the first translation unit uses in that thread.
#include "memo/memo.hpp"

void multitu_run_2(long i, bool* wrong) {
  memo::remember(i);
  if (memo::last() != i) *wrong = true;
}
