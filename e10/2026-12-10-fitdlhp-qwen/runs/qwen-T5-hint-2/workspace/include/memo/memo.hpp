// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// It is C++ thread_local data in every program, whether or not the program is compiled with
// OpenMP. The C++ runtime constructs the copy of a thread before the thread's first use and
// destroys it when the thread ends. This also covers the worker threads of OpenMP: the
// OpenMP runtimes create them as platform threads (pthread_create), for which the platform
// performs the initialization of thread_local data, and OpenMP 5.0 and later require support
// for the thread_local storage duration.
//
// #pragma omp threadprivate is deliberately not used: the OpenMP standard only guarantees
// that the threadprivate data of every thread other than the main thread are
// zero-initialized, so for a class type whose constructor must run, such as Record, they
// would be used before they were constructed.
//
// The variable is inline so that all translation units of a program, however each of them is
// compiled (with or without OpenMP), refer to the one and same object and the program links
// and behaves as one library in every combination of compile flags.
inline thread_local Record record;

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record); }

}  // namespace memo

#endif
