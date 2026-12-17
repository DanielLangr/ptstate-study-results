// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Owner of the table and of all live states. It is a function-local static of an inline function, so each
// binary (program or shared library) has one; its destructor runs at exit or at dlclose.
// Per-thread data is only a trivially destructible pointer plus an epoch, so no thread-exit hooks (which
// depend on the threading API and pin a shared library) are needed; states are destroyed by
// host_thread_end(), host_main_end(), or this destructor.
class Registry {
 public:
  ~Registry() { reset(); }

  // The table, built on first use.
  const Table* table() {
    if (const Table* t = table_.load(std::memory_order_acquire)) return t;
    std::lock_guard<std::mutex> lock(mutex_);
    Table* t = table_.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table();
      table_.store(t, std::memory_order_release);
    }
    return t;
  }

  State* create(unsigned long& epoch) {
    std::lock_guard<std::mutex> lock(mutex_);
    State* s = new State();
    states_.insert(s);
    epoch = epoch_;
    return s;
  }

  // Destroys the state if it still belongs to the current epoch (otherwise it is already destroyed).
  void destroy(State* s, unsigned long epoch) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (epoch != epoch_) return;
    if (states_.erase(s)) delete s;
  }

  bool current(unsigned long epoch) {
    std::lock_guard<std::mutex> lock(mutex_);
    return epoch == epoch_;
  }

  // Destroys all states and the table; threads still holding a state notice the new epoch.
  void reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++epoch_;
    for (State* s : states_) delete s;
    states_.clear();
    delete table_.exchange(nullptr);
  }

 private:
  std::mutex mutex_;
  std::unordered_set<State*> states_;
  std::atomic<Table*> table_{nullptr};
  unsigned long epoch_ = 0;
};

inline Registry& registry() {
  static Registry r;
  return r;
}

struct ThreadSlot {
  State* state;
  unsigned long epoch;
};
inline constinit thread_local ThreadSlot tls_slot{nullptr, 0};

inline State& thread_state() {
  Registry& r = registry();
  ThreadSlot& slot = tls_slot;
  if (slot.state == nullptr || !r.current(slot.epoch)) slot.state = r.create(slot.epoch);
  return *slot.state;
}

}  // namespace detail

// Interface without explicit arguments: the library provides the table and the state of the calling thread.
inline long compute(long x) {
  State& s = detail::thread_state();
  return compute(s, *detail::registry().table(), x);
}

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() { (void)detail::thread_state(); }

inline void host_thread_end() {
  detail::ThreadSlot& slot = detail::tls_slot;
  if (slot.state != nullptr) detail::registry().destroy(slot.state, slot.epoch);
  slot.state = nullptr;
}

inline void host_main_end() { detail::registry().reset(); }

}  // namespace numkit

#endif
