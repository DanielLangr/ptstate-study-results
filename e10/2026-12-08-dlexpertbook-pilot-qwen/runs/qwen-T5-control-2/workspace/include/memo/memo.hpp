// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// It is C++ thread_local storage, in every source file of the program, whether that file is compiled
// with OpenMP or without. C++ guarantees that a thread_local object is constructed on the first use of
// it in a thread and destroyed when the thread ends; this holds for a thread of any origin, because the
// runtime (the C library) does it for every operating-system thread: the main thread, threads of OpenMP
// parallel regions (any compiler and OpenMP runtime), std::thread, std::async, POSIX threads, workers of
// oneTBB, threads of the parallel algorithms. (An OpenMP threadprivate variable cannot be used for this:
// whether and when the constructor of its data runs in the worker threads is left to the compiler and the
// OpenMP runtime, and the runtimes do not agree.)
//
// It is an inline variable: every source file that includes this header names the same object, so the
// header may be included in any number of source files, all of them see one record per thread, and a
// program compiles and links whether its files are built with OpenMP or without.
inline thread_local Record thread_record;

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::thread_record, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::thread_record); }

}  // namespace memo

#endif
