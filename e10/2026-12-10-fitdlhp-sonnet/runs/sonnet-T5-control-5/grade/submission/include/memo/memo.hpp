// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread. It is C++ thread_local data in every build, with or without OpenMP:
// OpenMP threadprivate does not reliably construct class-type records (not in threads that OpenMP did not
// create, and not with every compiler), and a definition that depends on _OPENMP would differ between
// source files. An inline variable has one instance in the whole program.
struct Holder {
  static inline thread_local Record data;
};

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::Holder::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::Holder::data); }

}  // namespace memo

#endif
