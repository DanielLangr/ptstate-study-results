// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "record.hpp"

namespace memo {

namespace detail {

// The records are library-owned heap objects, registered so that finalize() can release them for threads
// that never end. The mechanism does not depend on the compiler or on OpenMP: a trivial thread_local slot.
// The registry is never destroyed: threads may end after static destruction.
struct Registry {
  std::mutex m;
  std::unordered_set<Record*> records;
};

inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

inline std::atomic<long>& generation() {
  static std::atomic<long>* g = new std::atomic<long>{0};
  return *g;
}

struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization, no destructor

// Releases the record early when the thread exits; nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation().load(std::memory_order_acquire) && r.records.erase(slot.record) != 0)
      delete slot.record;
    slot.record = nullptr;
  }
};

inline Record& own_record() {
  if (slot.record == nullptr || slot.gen != generation().load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    Record* rec = new Record;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    try {
      r.records.insert(rec);
    } catch (...) {
      delete rec;
      throw;
    }
    slot = {rec, generation().load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Optional: releases the records of all threads. Precondition: no other thread is inside the library until
// it returns. Records of threads still running at process exit are left on purpose. The library can be
// used again afterwards.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) delete rec;
  r.records.clear();
  detail::generation().fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
