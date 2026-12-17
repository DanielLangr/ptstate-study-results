// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: one per thread, constructed before the thread's first use of
// the library and destroyed when the thread ends.
//
// Every program keeps its records as thread_local data, whether or not it is compiled with OpenMP:
//
//  - #pragma omp threadprivate is not a substitute: OpenMP does not run the constructor of
//    Record for the per-thread copies it creates, and the OpenMP implementations disagree about
//    what those copies hold. With an OpenMP implementation that zero-initializes them, every
//    worker thread would use a record that was never constructed.
//  - threadprivate data only exists in the translation units compiled with OpenMP, so a program
//    that mixes such translation units with the rest would keep different records per
//    translation unit instead of one record per thread.
//  - OpenMP worker threads are ordinary operating-system threads, so thread_local data already
//    gives each of them its own record, constructed on first use in that thread and destroyed
//    when the thread ends.
//
// The inline static data member is the single record holder of the program: it may be defined in
// every translation unit that includes this header, and they all refer to the same one.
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
