// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is always a C++ thread_local, whatever the compiler flags: every
// translation unit sees the same definition (no ODR violation in mixed OpenMP / non-OpenMP builds), and the
// C++ runtime constructs it in every thread, including threads not created by OpenMP (OpenMP threadprivate
// data of class type is not constructed there by every compiler, e.g. Intel's). A function-local variable
// of an inline function is one entity program-wide.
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
