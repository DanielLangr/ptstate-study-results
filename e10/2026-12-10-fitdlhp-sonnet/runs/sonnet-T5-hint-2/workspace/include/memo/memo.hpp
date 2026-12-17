// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is always C++ thread_local data, whatever the program is compiled
// with: OpenMP threads are ordinary OS threads, so this is correct for threads of any API, and every
// translation unit (with or without OpenMP) uses the same single record. OpenMP threadprivate data with a
// constructor is not constructed reliably in all compilers, and is a different object than thread_local
// data, which would split the library in mixed builds. A function-local variable of an inline function is
// one object program-wide, so including this header in several source files links.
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
