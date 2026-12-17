// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// It is thread_local data in every translation unit of the program, whether or not that unit was
// compiled with OpenMP. The C++ runtime constructs it before the first use in each OS thread - a
// worker of an OpenMP team, a thread of std::thread or pthreads, a pool thread - and destroys it
// when that thread ends; only the owning thread ever destroys it, so no other thread can use a
// released record.
//
// Not threadprivate data of OpenMP (L9): with the Intel compiler, threadprivate objects of class
// type are used unconstructed in the threads other than the primary one, and the data is tied to
// the OpenMP runtime and its thread numbers. Not chosen by #ifdef _OPENMP: a program that mixes
// translation units compiled with and without OpenMP then names two different objects for the
// same record, and depending on the compiler it does not link or does not behave as one library.
//
// The declaration is inline so that every translation unit that includes this header refers to
// the same single record per thread instead of defining its own copy, which would not link.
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
