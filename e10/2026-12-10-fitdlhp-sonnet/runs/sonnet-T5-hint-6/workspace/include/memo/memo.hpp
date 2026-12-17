// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build: OpenMP threadprivate data
// is only set up for threads of the OpenMP runtime, not for threads created by other APIs, and its use
// would make the meaning of this header depend on the compile flags of each source file. The function is
// inline, so all source files share one definition and one record per thread.
inline Record& record() {
  thread_local Record data;
  return data;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record()); }

}  // namespace memo

#endif
