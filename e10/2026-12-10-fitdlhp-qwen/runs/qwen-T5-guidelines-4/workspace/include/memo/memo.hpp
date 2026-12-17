// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "record.hpp"

namespace memo {

namespace detail {

// The records are kept per OS thread with a C++ thread_local slot. Not `#pragma omp threadprivate`,
// and no selection of the mechanism by _OPENMP:
// - threadprivate objects of class type are used unconstructed in threads other than the primary
//   one with the Intel compiler, are tied to thread numbers instead of OS threads, and every
//   access calls the runtime;
// - a mechanism selected by #ifdef _OPENMP in a header differs between translation units compiled
//   with and without OpenMP: the program does not link (or keeps two different per-thread data,
//   depending on the compiler).
// A C++ thread_local is zero-initialized for every OS thread, whatever created it (the OpenMP
// runtime, std::thread, pthreads, a pool), so the same code is correct with or without OpenMP and
// in every translation unit of the program. The slot of a thread that is reused for unrelated work
// keeps its record, which is intended: the record is reusable data of the OS thread.

// Keeps every record reachable from the library, so one thread can release the records of all
// threads, including those of pool threads that never end (finalize()).
// why allocated with new and never destroyed: thread-exit hooks of runtimes may run after the
// static objects of the program are destroyed (L5).
struct Registry {
  std::mutex m;  // protects records
  std::unordered_set<Record*> records;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why std::atomic of a trivial type: it has no destructor, so it is valid for the whole life of
// the process, also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};  // incremented by finalize()

// The per-thread slot: a trivial type with constant initialization, so there is no initialization
// code on access and every new OS thread starts with a null slot (L9). It has no destructor, so
// it stays usable after the thread_local objects of the thread have been destroyed, e.g., when the
// library is used from a static destructor after main (L2).
// why inline: one slot per program although the header is included in several translation units,
// with or without OpenMP (L9).
struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the record when the OS thread exits. Why this only saves memory early and nothing
// depends on it: threads of a runtime may end during process exit, or never (L4). The owner keeps
// no pointer: the pointer stays in the slot.
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a record of an earlier generation has been released by
    // finalize(), and its address may belong to a newer record of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.records.erase(slot.record) != 0)
      delete slot.record;
    slot.record = nullptr;  // a later use in this thread creates a new record
  }
};

// The record of the calling thread, constructed before its first use. Fast path: one atomic load
// and one thread-local read, no lock. The record is fully constructed before its pointer is
// stored in the slot, so no thread can ever use a record that has not been constructed.
inline Record& own_record() {
  if (slot.record == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<Record> r(new Record);
    Registry& re = registry();
    std::lock_guard<std::mutex> lock(re.m);
    re.records.insert(r.get());
    slot = {r.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Releases the records of ALL threads.
// Precondition: no other thread is inside the library, now or until finalize() returns. The
//   library cannot check this. Typically called at the end of main, after all threads that use
//   the library have been joined or are idle workers of a pool.
// Without the call nothing is lost: the records stay reachable from the library until the process
//   ends, because a record is only memory.
// The library can be used again after the call.
// The records of threads that are still running when the process exits are intentionally left.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) delete rec;
  r.records.clear();
  // why a generation counter: the slots of the other threads still point to the released records;
  // the counter tells them to create new ones, which makes the library usable again. It does NOT
  // make finalize() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
