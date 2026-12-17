// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is thread_local data of C++ whatever the compiler flags: OpenMP
// threadprivate is not reliable for classes with constructors (some compilers do not construct the records
// of threads that OpenMP did not create), and choosing by _OPENMP would give the same inline entities
// different definitions in different source files (an ODR violation). The record is constructed on first
// use in each thread and destroyed when the thread ends.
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
