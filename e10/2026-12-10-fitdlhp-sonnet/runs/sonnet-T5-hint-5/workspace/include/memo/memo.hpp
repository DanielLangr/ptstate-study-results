// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build: OpenMP threadprivate data
// is only defined for OpenMP threads, is not constructed for other threads on some compilers, and makes the
// definitions differ between builds with and without OpenMP (an ODR violation). A function-local
// thread_local is constructed on first use in each thread, whatever API created it, and an inline function
// has a single definition across translation units.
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
