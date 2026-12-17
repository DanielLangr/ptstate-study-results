// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// The record lives in a C++ thread_local variable, and every translation unit of the program
// refers to the same variable, whether or not that translation unit was compiled with OpenMP:
//   - it is an inline variable, so several source files that include this header all denote the
//     same object and the program links (one definition, weak symbols);
//   - the choice of storage does not depend on _OPENMP, so a program in which some files are
//     compiled with OpenMP and others without uses one storage and the library behaves as one
//     library.
//
// The C++ standard constructs the variable in every thread before its first use and destroys it
// when the thread ends; that holds for the threads of the OpenMP runtime as well. The OpenMP
// threadprivate attribute is not used, because a threadprivate object with a non-trivial
// constructor is not guaranteed to be constructed in the copies that the worker threads get
// (the Intel compiler leaves them zero-initialized).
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
