// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {
namespace detail {

// The record of the calling thread.
//
// The storage is C++ thread_local in every translation unit, regardless of the compilation
// options:
//
//  - `inline` makes it one object per program, shared by all translation units that include
//    this header, so a program may include memo/memo.hpp in as many files as it likes.
//
//  - The kind of storage does not depend on whether the translation unit was compiled with
//    OpenMP, so a program mixing such units links and behaves as one library: every unit sees
//    the same record in a given thread.
//
//  - The C++ runtime constructs the instance in every thread that touches it -- including
//    threads created by an OpenMP runtime -- before the first use in that thread can happen,
//    and destroys it when the thread ends.
//
// OpenMP `threadprivate` storage is not an option here: it is initialized in new threads by
// copying the bytes of the value the object had before main, the constructor is never run in
// those threads, and the compilers do not even agree on what they copy. A Record in a worker
// thread would therefore be a never-constructed object.
inline thread_local Record data;

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::data); }

}  // namespace memo

#endif
