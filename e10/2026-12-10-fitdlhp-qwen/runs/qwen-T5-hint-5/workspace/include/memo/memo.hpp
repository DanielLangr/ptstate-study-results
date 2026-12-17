// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: one Record per thread, constructed before the thread's
// first use and destroyed when the thread ends.
//
// It is C++ thread_local data declared as an `inline` variable. That is the one storage that is
// correct no matter how the program is built, which is why it is used in every case instead of
// OpenMP's `threadprivate`:
//
//  * `inline` gives one shared definition of the variable, so a program that includes this header
//    in several source files links (there is no multiple definition), and every translation unit
//    refers to the same per-thread record.
//
//  * C++ thread_local behaves identically in every kind of thread the program can have -- the main
//    thread, std::thread, and OpenMP worker threads (which are ordinary OS threads). The record of
//    each thread is constructed before its first use and destroyed when the thread ends, on every
//    compiler. An OpenMP `threadprivate` variable is not a substitute: the runtime does not run
//    the constructor of a class type in the worker threads on every implementation, which is what
//    made the records look unconstructed in threads other than the main one under the Intel
//    compiler.
//
//  * Because the mechanism no longer depends on the per-translation-unit macro `_OPENMP`, a
//    program that compiles some of its source files with OpenMP and others without still keeps the
//    same per-thread record everywhere and behaves as one library.
inline thread_local Record data;

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::data, id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::data); }

}  // namespace memo

#endif
