// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>

namespace memo {

// L1: the explicit-state interface is Record itself (record.hpp): it may be constructed and used in
// any thread, and detail::store/detail::load work on a caller-provided record. The functions below
// (remember, last) are the same operations on the record that the library keeps for the calling
// thread; they are implemented on that interface.

namespace detail {

// why a registry: every record stays reachable from the library, so one thread can release the records
// of all threads, including those of runtime or pool threads that never end (L2, L4).
// why allocated with new and never deleted: worker threads may end, and run the destructor of Owner,
// after the static objects of the program have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects records
  std::unordered_set<Record*> records;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have
// been destroyed, e.g., when the library is used from a static destructor after main (L2, L4).
struct Slot {
  Record* rec;
  long gen;
};
// why constant initialization: no initialization code runs on first access in a thread (L9).
inline thread_local Slot slot{nullptr, 0};

// why an atomic of a trivial type has no destructor: valid for the whole life of the process, also
// during static destruction and in threads that end late (L5).
inline std::atomic<long> generation{0};  // incremented by finalize()

// why: releases the record when the OS thread exits. This only saves memory early; nothing depends on
// it, because threads of a runtime may end during process exit or never end at all (L4).
struct Owner {
  ~Owner() {
    if (slot.rec == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a record of an earlier generation has been released by finalize(), and
    // its address may belong to a newer record of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.records.erase(slot.rec) != 0)
      delete slot.rec;
    slot.rec = nullptr;  // a later use in this thread creates a new record
  }
};

// The record of the calling thread: created at the first use in the thread, released when the thread
// exits or by finalize(). Fast path: one atomic load and one thread-local read, no lock.
inline Record& own_record() {
  if (slot.rec == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<Record> rec(new Record);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.records.insert(rec.get());
    slot = {rec.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.rec;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Process-level finalization (optional): releases the records of ALL threads.
// Precondition: no other thread is inside the library, now or until finalize() returns. The library
// cannot check this. Typically called at the end of main, after all threads that use the library have
// been joined or are idle workers of a pool.
// Without the call nothing is lost: the records stay reachable from the library until the process
// ends, which is safe because a Record is only memory. The records of threads that are still running
// when the process exits are intentionally left.
// The library can be used again after the call.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) delete rec;
  r.records.clear();
  // why a generation counter: the slots of the other threads still point to the released records; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // finalize() safe while another thread is inside the library (L3).
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
