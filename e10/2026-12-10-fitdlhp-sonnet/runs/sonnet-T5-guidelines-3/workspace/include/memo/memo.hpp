// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "record.hpp"

namespace memo {

namespace detail {

// One mechanism for every build (no dependence on _OPENMP, no threadprivate): a trivial thread_local slot
// that points to a record owned by the library. All of it is inline, so every source file shares one copy.

// Never destroyed: threads may end after static destruction (and some never end).
struct Registry {
  std::mutex m;
  std::unordered_set<Record*> records;  // the records that exist, reachable from any thread
  std::atomic<long> generation{0};      // incremented by finalize()
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization, no destructor

// Releases the record when the thread exits. Only saves memory early; nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == r.generation.load(std::memory_order_acquire) && r.records.erase(slot.record) != 0)
      delete slot.record;
    slot.record = nullptr;
  }
};

// The record of the calling thread, constructed at first use in the thread.
inline Record& own_record() {
  Registry& r = registry();
  if (slot.record == nullptr || slot.gen != r.generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    Record* rec = new Record;
    std::lock_guard<std::mutex> lock(r.m);
    r.records.insert(rec);
    slot = {rec, r.generation.load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Optional: destroys the records of all threads. Precondition: no other thread is inside the library.
// Without the call nothing is lost; records of threads still running at process exit are left on purpose.
// The library can be used again afterwards.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) delete rec;
  r.records.clear();
  r.generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
