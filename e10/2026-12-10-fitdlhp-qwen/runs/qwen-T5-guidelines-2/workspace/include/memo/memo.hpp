// memo: a header-only library that keeps one record per thread. See README.md.
//
// The record of a thread is created at the first use in that thread, is kept in a registry owned by the
// library, and is released when the thread ends or by memo::finalize(). The thread reaches its record
// through a trivial thread-local slot; the record itself lives in the heap. The mechanism does not depend
// on the origin of the thread (OpenMP, std::thread, pthreads, a pool), on the OpenMP runtime, or on how
// the translation unit was compiled: the library uses no threadprivate, no POSIX key destructor, and no
// #ifdef _OPENMP, and all definitions are inline, so a program that includes this header in several
// translation units links against one copy of the state and behaves as one library.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

namespace memo {

namespace detail {

// why: std::atomic of a trivial type has no destructor, so it is valid for the whole life of the process,
// also during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};   // incremented by finalize()
inline std::atomic<long> n_records{0};    // T3: records created and not yet released

// why a registry: every record stays reachable from the library, so one thread can release the records of
// all threads, including those of workers that never end (L2).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the process have been destroyed (L5); finalize() releases the records but not the registry.
struct Registry {
  std::mutex m;  // protects records
  std::unordered_set<Record*> records;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
// why a trivial type with constant initialization: no initialization code on access; the variable is the
// same in every thread of any origin and in every translation unit, whether or not it is compiled with
// OpenMP, and it is the only per-thread object of the library (L9).
struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot{nullptr, 0};

// why: releases the record when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a record of an earlier generation has been released by finalize(), and its
    // address may belong to a newer record of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.records.erase(slot.record) != 0) {
      delete slot.record;
      n_records.fetch_sub(1, std::memory_order_relaxed);
    }
    slot.record = nullptr;  // a later use in this thread creates a new record
  }
};

// The record of the calling thread, created at the first use in the thread. Fast path: one atomic load and
// one thread-local read, no lock.
inline Record& own_record() {
  if (slot.record == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<Record> rec(new Record);
    n_records.fetch_add(1, std::memory_order_relaxed);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.records.insert(rec.get());
    slot = {rec.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Releases the library-owned records of ALL threads. Call it at most once per phase, and only when the
// precondition holds (P3): all threads that use the library are joined or are idle workers of a pool that
// will not call the library again.
// Precondition: no other thread is inside the library, now or until finalize() returns; the library cannot
//   check this. Typically called at the end of main, after all threads that use the library have been
//   joined or are idle workers of a pool.
// The call is optional: a record is only memory, and the records of threads that are still running when
//   the process exits are intentionally left.
// A thread that uses the library after the call gets a new record; a value stored before the call is not
//   kept.
// The library can be used again after the call.
// If this copy of the library is unloaded with dlclose, the call must happen before the unload; a copy of
//   the header in another module with hidden symbols has its own registry and needs its own call (L10).
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) {
    delete rec;
    detail::n_records.fetch_sub(1, std::memory_order_relaxed);
  }
  r.records.clear();
  // why a generation counter: the slots of the other threads still point to the released records; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // finalize() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
}

// T3: records that exist now, created and not yet released, of this copy of the library.
inline long live_records() { return detail::n_records.load(std::memory_order_relaxed); }

}  // namespace memo

#endif
