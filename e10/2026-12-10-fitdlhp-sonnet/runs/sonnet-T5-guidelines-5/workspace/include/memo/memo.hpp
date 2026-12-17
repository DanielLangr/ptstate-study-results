// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

namespace memo {

namespace detail {

// The slot has a trivial type and constant initialization: it needs no initialization code, and it stays
// usable after the thread_local objects of the thread have been destroyed. All variables are inline, so
// every source file, with or without OpenMP, uses the same one. The mechanism is C++ thread_local for all
// threads (OpenMP, std::thread, pthreads, pools), independent of _OPENMP.
struct Slot {
  Record* record;
  bool dead;  // the Owner of this thread has run
};
inline thread_local Slot slot = {nullptr, false};

// Destroys the record when the thread ends. Only releases early; nothing depends on it.
struct Owner {
  ~Owner() {
    delete slot.record;
    slot.record = nullptr;
    slot.dead = true;
  }
};

// The record of the calling thread, constructed at its first use.
inline Record& own_record() {
  if (slot.record == nullptr) {
    if (!slot.dead) {
      thread_local Owner owner;  // registers the thread-exit release; first use in this thread
      (void)owner;
    }
    // After the Owner has run (use during thread teardown), the record is left to the process.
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
