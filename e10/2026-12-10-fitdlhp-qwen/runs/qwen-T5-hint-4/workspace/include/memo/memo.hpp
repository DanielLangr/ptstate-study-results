// memo: a header-only library that keeps one record per thread. See README.md.
#ifndef MEMO_MEMO_HPP
#define MEMO_MEMO_HPP

#include "record.hpp"

#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace memo {

namespace detail {

// The record of the calling thread: one per thread, constructed before the thread's first use
// of the library and destroyed when the thread ends.
//
// The records are kept in a process-wide registry, indexed by the id of the owning thread, and
// a per-thread thread_local guard erases the thread's record from the registry when the thread
// ends. This works for every kind of thread (the main thread, pthreads, OpenMP workers, and
// std::thread) and in every build: a program compiled with or without OpenMP, and a program in
// which some translation units are compiled with OpenMP and others without, always sees one
// record per thread, no matter how many of its source files include this header.
//
// The registry is a function-local static object of an inline function: the standard
// guarantees that the function-local static objects of the same inline function are the same
// object in the whole program, which makes the registry usable from a header. It is allocated
// and never deallocated, so that it outlives every thread, including threads that end while
// the process is already terminating, when ordinary static objects may already be destroyed.
//
// The record is deliberately not OpenMP threadprivate data, although the program may be
// compiled with OpenMP: the initializer of a threadprivate variable of a class type is
// evaluated in the context of the first master thread, and each other thread's copy is
// initialized from the master's value, which is not defined for a type whose copy operations
// are deleted (as Record's) and gives unconstructed copies on some compilers (e.g., the Intel
// compiler); a thread that never enters a parallel region has no initialized copy at all; and
// threadprivate data cannot be used at all from translation units compiled without OpenMP.
// A per-thread C++ object such as a function-local static thread_local is also not enough: in
// an inline function it is not one object for the whole program, so different source files
// would keep different records for the same thread.

class Registry {
 public:
  // The record of the thread, constructed on the first call for the thread.
  Record& entry_for(std::thread::id id) {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = entries.find(id);
    if (it == entries.end())
      it = entries.emplace(id, std::make_unique<Record>()).first;
    return *it->second;
  }

  // Destroys the record of the thread. Called when the thread ends.
  void erase(std::thread::id id) {
    std::lock_guard<std::mutex> lock(mutex);
    entries.erase(id);
  }

 private:
  std::mutex mutex;
  std::unordered_map<std::thread::id, std::unique_ptr<Record>> entries;
};

inline Registry& registry() {
  // Never deallocated: the registry must outlive every thread of the program.
  static Registry& reference = *new Registry;
  return reference;
}

class ThreadGuard {
 public:
  ThreadGuard() : thread_id(std::this_thread::get_id()) {}
  ~ThreadGuard() { registry().erase(thread_id); }
  std::thread::id id() const { return thread_id; }

 private:
  std::thread::id thread_id;
};

// The guard of the calling thread: makes sure the thread's record is destroyed when the
// thread ends. Each translation unit keeps its own guard for a given thread; erasing the
// record is idempotent, so they all agree.
inline ThreadGuard& guard_of_this_thread() {
  static thread_local ThreadGuard guard;
  return guard;
}

inline Record& record_of_this_thread() {
  ThreadGuard& guard = guard_of_this_thread();
  return registry().entry_for(guard.id());
}

}  // namespace detail

// Stores id in the record of the calling thread.
inline void remember(long id) { detail::store(detail::record_of_this_thread(), id); }

// Returns the value that the calling thread stored last, or 0 if it has stored none.
inline long last() { return detail::load(detail::record_of_this_thread()); }

}  // namespace memo

#endif
