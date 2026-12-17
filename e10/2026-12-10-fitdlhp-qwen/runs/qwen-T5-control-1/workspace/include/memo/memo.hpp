// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread.
//
// The storage has C++ thread storage duration in every build: every thread of the process — the
// main thread, threads created by std::thread, and the threads of an OpenMP team — gets its own
// copy, constructed (by the default constructor) before the thread's first use and destroyed when
// the thread ends. The C++ runtime guarantees this for all of them on every compiler, while
// `#pragma omp threadprivate` would require constructing each team thread's copy from the master's
// one (for a type such as Record, whose copy constructor is deleted, that is not portable).
//
// Choosing the storage by the program's compile flags is what broke the library in two more ways:
// a translation unit compiled with OpenMP defined a different variable than one compiled without,
// so a program whose translation units were compiled differently did not link, or linked but
// behaved as two libraries. One definition for all translation units removes the problem.
//
// The member is declared inline so that every translation unit that includes this header names the
// one and the same variable instead of redefining it.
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
