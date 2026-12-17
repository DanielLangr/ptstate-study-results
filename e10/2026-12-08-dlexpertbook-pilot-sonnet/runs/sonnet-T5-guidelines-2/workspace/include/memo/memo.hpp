// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread, constructed at first use and destroyed when the thread ends. A C++
// thread_local works in threads of any origin; being an inline function, it is one record per thread for
// every source file, with or without OpenMP (no threadprivate, no choice by _OPENMP).
inline Record& own_record() {
  static thread_local Record data;
  return data;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

}  // namespace memo

#endif
