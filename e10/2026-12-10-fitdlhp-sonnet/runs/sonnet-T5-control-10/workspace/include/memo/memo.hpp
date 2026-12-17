// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is always C++ thread_local data, whatever the program is compiled
// with: OpenMP threadprivate is not honored for class types by every compiler, and a choice that depends
// on -fopenmp would make these inline functions differ between translation units (ODR violation).
// The function-local variable is constructed on first use, and there is one per thread in the program.
inline Record& record() {
  static thread_local Record data;
  return data;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record()); }

}  // namespace memo

#endif
