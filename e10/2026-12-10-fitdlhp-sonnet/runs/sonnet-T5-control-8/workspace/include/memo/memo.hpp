// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. Always C++ thread_local, whatever the compiler options: OpenMP
// threadprivate is not reliable for class types (some compilers do not construct it in worker threads) and
// would make the definition differ between source files. A function-local thread_local in an inline
// function yields one record per thread across all translation units.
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
