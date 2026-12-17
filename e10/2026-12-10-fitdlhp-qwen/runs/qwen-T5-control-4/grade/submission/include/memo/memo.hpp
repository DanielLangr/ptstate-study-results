// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: one per OS thread, owned by C++ thread_local storage.
//
// It is constructed on first use in the thread and destroyed when the thread ends.
//
// The storage deliberately does not depend on how the program is compiled. OpenMP worker
// threads are ordinary OS threads on Linux, so C++ per-thread storage gives every OpenMP
// thread its own record too, and the library behaves as one library no matter which
// translation units are compiled with OpenMP. (OpenMP threadprivate data cannot be used
// here: its per-thread construction is implementation-defined, and it cannot be shared
// between translation units in a header-only library.)
inline Record& storage() {
  static thread_local Record record;
  return record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::storage(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::storage()); }

}  // namespace memo

#endif
