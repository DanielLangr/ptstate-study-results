// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace memo {

namespace detail {

// The records are owned by the library (L2): a thread gets its record at its first use, the library
// creates it and releases it when the thread exits or when finalize() is called. The explicit-state
// interface is store() and load() of record.hpp, which take the record as an argument and may be called
// from any thread (L1).
//
// The mechanism is the C++ thread_local storage of a pointer, and it is the same in every program. The
// library does not use OpenMP threadprivate: the copies of threadprivate data in the threads other than
// the primary one are not initialized, so the record of a class type would be used unconstructed there
// (it is also tied to OpenMP thread numbers instead of OS threads, and each access calls the runtime).
// The library does not choose the mechanism by _OPENMP either: a program with translation units compiled
// with and without OpenMP would then get two definitions of one state, and the library would not behave
// as one. Whether a translation unit is compiled with OpenMP or not does not matter: it compiles the
// same code (L9).

// The record of the calling thread, and the generation it was created in.
// why a trivial type with constant initialization and no destructor: the slot is readable also after the
// thread_local objects of the thread have been destroyed, e.g. when the library is used from a static
// destructor of the main thread after main.
struct Slot {
  Record* state;
  long gen;
};
inline thread_local Slot slot{nullptr, 0};

// The records of all threads, and the current generation.
// why allocated with new and never destroyed: a worker thread may exit, and run the destructor of the
// Owner, after the static objects of the program have been destroyed; a registry with static storage
// would be destroyed, and the exit would use it (L5).
struct Registry {
  std::mutex m;
  std::unordered_set<Record*> states;
  std::atomic<long> generation{0};
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a generation counter: after finalize() released the records, the slots of the other threads still
// point to released addresses; the counter tells them to create new records, which makes the library
// usable again.
//
// Releases the record of the thread when the thread exits. why it exists: this saves memory early. why
// nothing may depend on it: the threads of a runtime may end during the process exit or never, and a
// record that is left is never a wrong result (L4). why the generation check in the destructor: the
// record may have been released by finalize(), and its address may belong to a new record of another
// thread by now.
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == r.generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new record
  }
};

// The record of the calling thread: created at the first use in the thread, owned by the library.
// Fast path: one thread-local read and one atomic load, no lock. No OpenMP construct and no per-thread
// call of the program are needed (L6).
inline Record& own_state() {
  if (slot.state == nullptr || slot.gen != registry().generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;  // constructed once per thread, destroyed when the thread exits
    (void)owner;
    Record* s = new Record;  // constructed before its first use; created outside the lock
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s);
    slot = {s, r.generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_state(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_state()); }

// Optional process-level finalization (L3): releases the records of all threads.
// Precondition: no other thread is inside the library, now or until finalize() returns; the library
// cannot check this. The library can be used again after the call: every thread creates a new record at
// its next use. The records of the threads that are still running when the process exits are left on
// purpose: releasing a record is only memory management, and nothing that must happen depends on it.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* s : r.states) delete s;
  r.states.clear();
  r.generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
