// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// `inline`: exactly one such object exists in the whole program, whatever the number of
// translation units that include this header and whatever flags each of them was compiled
// with. In particular, a file that is compiled with OpenMP and a file that is compiled
// without it use the very same per-thread record, so the library behaves as one library in
// mixed builds.
//
// `thread_local`: each operating-system thread has its own copy, which the C++ runtime
// constructs the first time that thread uses it and destroys when the thread ends, for
// threads of any origin: the main thread, the threads of OpenMP parallel regions,
// std::thread, std::async, POSIX threads, oneTBB tasks, and the threads of the C++ standard
// library parallel algorithms. OpenMP's `threadprivate` cannot be used for this purpose:
// in every thread but the main one it is zero-initialized and its constructor never runs.
struct Holder {
  inline static thread_local Record data;
};

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::Holder::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::Holder::data); }

}  // namespace memo

#endif
