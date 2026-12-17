// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: one per OS thread, the same in every translation unit of the
// program.
//
// Always a C++ thread_local, with one mechanism for the whole program, however it is compiled (L9,
// L10):
// - not chosen by _OPENMP: the OpenMP translation units and the others would keep different records
//   per thread, or the program would not link at all, the OpenMP and the plain definitions of the
//   same entity not matching;
// - not #pragma omp threadprivate: with the Intel compiler, an object of class type is used
//   unconstructed in every thread other than the primary one (its copy is initialized without the
//   constructor);
// - not a POSIX key: its destructor never runs for the main thread.
//
// inline: one entity per thread for the whole program, defined once in this header however many
// translation units include it.
//
// In each thread, the constructor of Record runs before its first use, and its destructor runs
// when the thread ends.
inline thread_local Record data{};

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::data); }

}  // namespace memo

#endif
