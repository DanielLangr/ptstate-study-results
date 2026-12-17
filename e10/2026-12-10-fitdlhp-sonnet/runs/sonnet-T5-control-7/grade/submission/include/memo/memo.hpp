// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is always a C++ thread_local, whatever the compiler and whether
// OpenMP is enabled, so that every translation unit agrees on one definition (ODR) and no OpenMP runtime
// has to construct it. A function-local thread_local is constructed on first use in each thread, and the
// inline function can be included in any number of source files.
inline Record& data() {
  static thread_local Record r;
  return r;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::data(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::data()); }

}  // namespace memo

#endif
