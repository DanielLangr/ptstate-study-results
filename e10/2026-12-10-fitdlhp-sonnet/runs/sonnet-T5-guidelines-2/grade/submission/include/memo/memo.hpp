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

// The records are the same for every way of compiling and for threads of any origin (OpenMP, std::thread,
// pthreads, pools): a trivial thread_local slot points to a record that is created at first use.
struct Registry {
  std::mutex m;
  std::unordered_set<Record*> records;
  std::atomic<long> generation{0};
};

// Never destroyed: threads may end after the static objects have been destroyed.
inline Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

struct Slot {
  Record* record;
  long gen;
};
inline thread_local Slot slot = {nullptr, 0};  // constant initialization, no destructor

// Releases the record early when the thread ends. Nothing depends on it.
struct Owner {
  ~Owner() {
    if (slot.record == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // A record of an earlier generation has been destroyed by finalize().
    if (slot.gen == r.generation.load(std::memory_order_acquire) && r.records.erase(slot.record) != 0)
      delete slot.record;
    slot.record = nullptr;
  }
};

inline Record& own_record() {
  Registry& r = registry();
  if (slot.record == nullptr || slot.gen != r.generation.load(std::memory_order_acquire)) {
    thread_local Owner owner;
    (void)owner;
    std::unique_ptr<Record> rec(new Record);
    std::lock_guard<std::mutex> lock(r.m);
    r.records.insert(rec.get());
    slot = {rec.release(), r.generation.load(std::memory_order_acquire)};
  }
  return *slot.record;
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::own_record(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::own_record()); }

// Optional: destroys the records of all threads. Precondition: no other thread is inside the library.
// Records of threads that end are destroyed without it; the library is usable afterwards.
inline void finalize() {
  detail::Registry& r = detail::registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (Record* p : r.records) delete p;
  r.records.clear();
  r.generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace memo

#endif
