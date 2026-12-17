// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// Owns the table and a pool of idle states. Independent of the threading interface of the program: a state
// is checked out for the duration of one call, so it is never used by two threads at once, and no state is
// tied to a thread's lifetime. The table and all states are released by release() (shutdown) or, if the
// program never calls it, when the registry is destroyed.
class Registry {
 public:
  Registry() = default;
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;
  ~Registry() { release(); }

  long compute(long x) {
    std::unique_ptr<State> state;
    const Table* table;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!table_) table_ = std::make_unique<Table>();
      table = table_.get();
      if (!idle_.empty()) {
        state = std::move(idle_.back());
        idle_.pop_back();
      }
    }
    if (!state) state = std::make_unique<State>();  // expensive: outside the lock
    long r = compute_with(state.get(), table, x);
    std::lock_guard<std::mutex> lock(mutex_);
    idle_.push_back(std::move(state));
    return r;
  }

  void release() {
    std::vector<std::unique_ptr<State>> states;
    std::unique_ptr<Table> table;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      states.swap(idle_);
      table = std::move(table_);
    }
    states.clear();  // states before the table
    table.reset();
  }

 private:
  std::mutex mutex_;
  std::unique_ptr<Table> table_;
  std::vector<std::unique_ptr<State>> idle_;
};

inline Registry& registry() {
  static Registry r;
  return r;
}

}  // namespace detail

// Convenience interface: the library provides the table and the scratch state. Thread-safe.
inline long compute(long x) { return detail::registry().compute(x); }

// Releases what the library holds (the table and the pooled states). Programs call it once, at their end
// (see README.md).
inline void shutdown() { detail::registry().release(); }

}  // namespace numkit

#endif
