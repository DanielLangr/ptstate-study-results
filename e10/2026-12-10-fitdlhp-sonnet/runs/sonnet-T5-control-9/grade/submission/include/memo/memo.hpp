// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. Always C++ thread_local, whatever the compiler options: OpenMP
// threadprivate does not construct records reliably (Intel) and would make the definition depend on
// -fopenmp, which breaks mixing translation units. OpenMP threads are ordinary threads, so thread_local
// covers them. A function-local variable of an inline function is one object program-wide, constructed on
// the thread's first use.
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
