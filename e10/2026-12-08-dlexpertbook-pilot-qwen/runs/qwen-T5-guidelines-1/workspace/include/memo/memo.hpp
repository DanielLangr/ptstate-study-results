// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The record of the calling thread: one per OS thread, created at the first use in the thread and
// destroyed when the thread ends, in every thread of every origin (main, an OpenMP parallel region
// of any compiler and runtime, std::thread, std::async, POSIX threads, a TBB worker, a thread of
// the parallel algorithms), and the same record in every translation unit that includes this
// header, whether it is compiled with OpenMP or without.
//
// Not `#pragma omp threadprivate`: such a variable is kept per translation unit, so the source
// files of one program would keep different records; and with the Intel compiler its data are used
// unconstructed in the threads other than the main one (its constructor never runs in them).
// Not a mechanism chosen by `_OPENMP`: a program whose source files are compiled with and without
// OpenMP would then mix two mechanisms, and its symbols would not link with every compiler.
//
// why a slot of a trivial type with constant initialization and without a destructor (L9): every
// thread starts with slot.record == nullptr, no TLS initialization code has to run in the thread,
// and the slot stays usable after the thread_local objects of the thread are destroyed, e.g. when
// the library is used from a static destructor after main.
struct Slot {
  Record* record;
};

inline thread_local Slot slot = {nullptr};

// why: the record of a thread that ends is destroyed when the thread ends, whatever its origin,
// and the destruction touches nothing with static storage duration (L5), not even when the
// thread-exit hooks of a runtime's workers run after the static objects of the program are
// destroyed: the record is on the heap, and the slot is a thread_local variable without a
// destructor. Nothing that must happen depends on the destruction (L4): remember() and last()
// create the record at the first use in the thread, so a later use in a thread that is still
// running gets a new record.
struct Owner {
  ~Owner() {
    if (slot.record != nullptr) {
      delete slot.record;
      slot.record = nullptr;
    }
  }
};

// The record of the calling thread, created at the first use in this thread.
inline Record& record() {
  if (slot.record == nullptr) {
    // why a thread_local object with a destructor, constructed at the first use in the thread: it
    // is constructed once in this thread and destroyed when the thread ends, whatever its origin.
    thread_local Owner owner;
    (void)owner;
    slot.record = new Record();
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record()); }

}  // namespace memo

#endif
