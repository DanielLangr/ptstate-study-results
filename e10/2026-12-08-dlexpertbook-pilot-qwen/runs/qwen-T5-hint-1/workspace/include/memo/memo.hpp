// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread, in C++ thread_local storage. It is
// constructed on the first use in each thread and destroyed when that thread
// ends, in threads of every origin the library supports: the main thread,
// OpenMP teams, std::thread and std::async, POSIX threads, oneTBB worker
// threads, and the threads of the standard library parallel algorithms.
//
// Why not #pragma omp threadprivate (the pre-C++20 approach)?
//  - The OpenMP specification only initializes the master thread's copy of a
//    threadprivate variable normally; the copies of all other threads are
//    merely zero-initialized. On runtimes that honor this (the Intel one),
//    the record's constructor never runs in OpenMP workers and every use
//    there is a use of an unconstructed record. Runtimes that copy the
//    master's value instead make the choice of storage depend on the OpenMP
//    implementation, not on the library.
//  - A definition of the storage that depends on _OPENMP cannot be shared by
//    translation units that are compiled with and without OpenMP: the two
//    would declare different objects for the same thread, and the
//    non-inline definitions in every including translation unit would not
//    link at all.
//
// C++ thread_local has none of these problems: the runtime constructs the
// object before its first use in a thread and destroys it at thread exit
// without distinguishing how the thread was created, and `inline` makes the
// object a single entity of the program no matter which, how many, and with
// which flags its translation units are compiled.
inline thread_local Record data;

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::data); }

}  // namespace memo

#endif
