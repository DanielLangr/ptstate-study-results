// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build, with or without OpenMP:
// OpenMP threadprivate is not reliable for class types (some compilers do not construct the records of
// threads other than the main thread) and would make the definition differ between translation units.
// A function-local thread_local is constructed on first use in any thread, whichever API created it, and
// is one object per thread across all translation units because the function is inline.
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
