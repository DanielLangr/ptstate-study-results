// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The mechanism does not depend on how the program is compiled (no threadprivate, no _OPENMP): every
// source file, with or without OpenMP, and every compiler uses the same inline variables, so there is one
// record per thread for the whole program.
//
// The slot is trivial and constant-initialized: it needs no initialization code and stays usable while
// thread_local objects of the thread are destroyed.
struct Slot {
  Record* record;
};
inline thread_local Slot slot = {nullptr};

// Deletes the record when the thread exits. This only releases memory early; threads of a runtime may
// never end, and nothing depends on it.
struct Owner {
  ~Owner() {
    delete slot.record;
    slot.record = nullptr;
  }
};

inline Record& own_record() {
  if (slot.record == nullptr) {
    thread_local Owner owner;  // registered once per thread, at the first use
    (void)owner;
    slot.record = new Record;
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

}  // namespace memo

#endif
