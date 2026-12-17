// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data whatever the compiler options are (no OpenMP
// threadprivate), so that threads of any origin get a constructed record, and all source files of a program,
// with or without OpenMP, share one record per thread (one inline variable).
struct Holder {
  static inline thread_local Record data{};
};

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::Holder::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::Holder::data); }

}  // namespace memo

#endif
