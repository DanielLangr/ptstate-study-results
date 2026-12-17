// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// One inline thread_local variable is a single entity shared by all translation units of a
// program, whatever each of them was compiled with, and it gives every thread of the process --
// the main thread, OpenMP worker threads, std::thread, threads created any other way -- an
// instance of its own, dynamically constructed before its first use in the thread and destroyed
// when the thread ends.
//
// thread_local, rather than the OpenMP threadprivate attribute, is what keeps the library one
// library: a per-translation-unit choice between the two (based on _OPENMP) would define the
// same variable differently in different translation units of a mixed build, and threadprivate
// storage is initialized differently by different compilers, so the record cannot rely on the
// threadprivate constructor having run.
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
