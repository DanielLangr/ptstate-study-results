// memo: a header-only library that keeps one record per thread. See README.md.
//
// Records are created at the first use in a thread, by the C++ runtime's thread_local storage, whatever the
// compiler, the OpenMP setting, or the origin of the thread. A thread_local owner releases the record when
// the thread ends; nothing depends on that (threads of a pool may never end). finalize() releases the
// records of all threads at once.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "record.hpp"

namespace memo {

namespace detail {

// Never destroyed: threads may end after static destruction (L5).
struct Registry {
  std::mutex m;
  std::unordered_set<Record*> records;
};
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// Incremented by finalize(); slots of an older generation point to released records.
inline std::atomic<long> generation{0};

// Trivial type, constant initialization: usable at any time in the life of the thread.
struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};

// Releases the record early when the thread exits; saves memory only.
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    if (slot.gen == generation.load(std::memory_order_acquire) && r.records.erase(slot.record) != 0)
      delete slot.record;
    slot.record = nullptr;
  }
};

inline Record& own_record() {
  if (slot.record == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    Record* rec = new Record;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.records.insert(rec);
    slot = {rec, generation.load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Optional: releases the records of all threads. Precondition: no other thread is inside the library until
// it returns. Records are only memory, so without this call nothing is lost. The library can be used again.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* rec : r.records) delete rec;
  r.records.clear();
  detail::generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
