// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread, constructed at its first use and destroyed when the thread ends. It is a
// C++ thread_local in every build (never OpenMP threadprivate), so that threads of any origin work and all
// source files agree on one definition. The function is inline: one record per thread in the whole program.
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
