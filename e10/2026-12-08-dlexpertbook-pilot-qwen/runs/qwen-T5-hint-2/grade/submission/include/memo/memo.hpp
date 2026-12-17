// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// C++ thread_local storage is the only mechanism that gives the same record to the same thread in
// every situation the library must support:
//
//   - threads of any origin. Every origin listed in the README -- the main thread, threads of
//     OpenMP parallel regions (any OpenMP runtime: libgomp, libiomp, libomp), std::thread,
//     std::async, POSIX threads, oneTBB task executors, and the parallel algorithms of the
//     standard library -- creates ordinary OS threads, and the C++ runtime constructs a
//     dynamically initialized thread_local object in each of them before its first use and
//     destroys it when the thread ends. OpenMP threadprivate data cannot be used: some
//     runtimes (Intel's) leave the per-thread copies of class-type threadprivate data
//     unconstructed, and it is not available in translation units compiled without OpenMP.
//   - translation units of any compilation mode. The choice of mechanism must not depend on
//     _OPENMP, which is defined per translation unit: if some files were compiled with OpenMP
//     and others without, a #ifdef on it would create two distinct variables (one threadprivate,
//     one thread_local) under one name, an ODR violation -- the program would not build, or it
//     would keep two records for a thread and remember() would not be visible to last() across
//     files.
//
// The record lives in a function-local static: a static of an inline function is a single object
// shared by all translation units that include this header (no multiple-definition error), and
// thread_local gives it one instance per thread, constructed on first use in that thread.

inline Record& record() {
  static thread_local Record current;
  return current;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record()); }

}  // namespace memo

#endif
