// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build, so that all source files of
// a program share one record per thread whether or not they use OpenMP, and so that it is constructed on
// first use in threads of any origin (OpenMP, std::thread, pthreads, TBB, ...).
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
