// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build, whether or not OpenMP is
// enabled: OpenMP threads are ordinary OS threads, so this serves threads of any API, and every translation
// unit shares the one inline function (and so the one record per thread). OpenMP threadprivate is not used:
// some runtimes do not construct it in threads other than the main one, and it cannot be shared with code
// compiled without OpenMP.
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
