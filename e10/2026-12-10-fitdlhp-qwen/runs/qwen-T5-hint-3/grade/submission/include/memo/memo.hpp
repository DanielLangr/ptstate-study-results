// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// The record is kept as C++ thread_local data in every configuration of the program, including
// programs that are built with OpenMP:
//
//  - An OpenMP thread is an ordinary operating-system thread, and every OS thread of a program
//    has its own copy of a thread_local object, which the C++ runtime constructs before any code
//    of the thread runs and destroys when the thread ends. So thread_local data gives exactly
//    one record per OpenMP thread, just as it does for threads created in any other way.
//
//  - OpenMP's threadprivate data is not a portable substitute for thread_local and is therefore
//    not used, even when the program is built with OpenMP:
//      * it is a property of a translation unit: a variable can be threadprivate only if the
//        translation unit in which it is defined is compiled with OpenMP. In a program in which
//        some translation units are built with OpenMP and others without, there is no single
//        storage the whole program could agree on, so the library would not be one library (or
//        the program would not even link).
//      * the per-thread copies of a threadprivate object with a non-trivial constructor are not
//        handled consistently by the OpenMP implementations: some of them leave the copies in
//        worker threads zero-initialized, so the constructor never runs for them.
//
//  - The record is an inline variable so that this header may be included in any number of
//    translation units of a program: all of them refer to the one and same object per thread.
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
