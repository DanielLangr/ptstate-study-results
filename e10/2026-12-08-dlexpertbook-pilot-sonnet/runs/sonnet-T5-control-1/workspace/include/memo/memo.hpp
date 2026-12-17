// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data whatever the build flags are: OpenMP
// threadprivate would make the library differ between OpenMP and non-OpenMP translation units, and is not
// constructed in threads of every origin. A function-local thread_local is constructed on first use in each
// thread and destroyed when the thread ends; the inline function is one entity across translation units.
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
