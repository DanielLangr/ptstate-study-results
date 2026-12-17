// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: C++ thread_local in every build mode (never OpenMP threadprivate, which
// depends on the compiler and on -fopenmp per source file). The inline function has one record per thread
// across all source files, constructed at the first use in the thread, whatever the origin of the thread.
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
