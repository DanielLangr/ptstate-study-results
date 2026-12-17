// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <cstddef>
#include <mutex>
#include <thread>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Computes 2 * x + 1 using the library's own table and a scratch state owned by the calling thread.
// The result is the same as compute(state, table, x) with a freshly built table and state. The library
// provides both: exactly one table exists while the library holds it, and each thread that calls the
// library gets its own state, built lazily on first use. It is thread-safe: the computation is read-only
// on the table and uses only the state of the calling thread.
inline long compute(long x);

// Releases what the library holds: the table and the per-thread states. Programs call it once, at their
// end (see README.md); the call is idempotent, and a later call of the library rebuilds what it needs.
inline void shutdown();

namespace detail {

// A state, as tracked by the registry of the per-thread states.
struct StateEntry {
  std::thread::id owner;
  State* state;
};

// The global table and the registry of per-thread states. All library resources live here. The mutex
// guards the table pointer and the registry; holding it while constructing, using, or destroying a
// table or a state is harmless, because none of those objects takes the mutex.
struct Storage {
  std::mutex mutex;
  Table* table = nullptr;
  StateEntry* states = nullptr;
  size_t nstates = 0;
  size_t capacity = 0;
};

// The storage, alive until the process (or the shared library) goes away.
inline Storage g_storage;

// The table, built on first use and released by shutdown(). At most one table exists at any time.
inline Table* table_locked() {
  Storage& s = g_storage;
  if (s.table == nullptr) s.table = new Table();
  return s.table;
}

// Finds the state of a thread in the registry, or a gap if the thread has no state.
inline size_t find_state_locked(Storage& s, const std::thread::id& id, State** where) {
  for (size_t i = 0; i < s.nstates; ++i) {
    if (s.states[i].owner == id) {
      *where = s.states[i].state;
      return i;
    }
  }
  for (size_t i = 0; i < s.nstates; ++i)
    if (s.states[i].state == nullptr)
      return i;
  return s.nstates;
}

// Grows the registry to a minimum capacity, if needed.
inline void reserve_locked(Storage& s, size_t need) {
  if (need <= s.capacity) return;
  size_t capacity = s.capacity == 0 ? 4 : s.capacity;
  while (capacity < need) capacity *= 2;
  StateEntry* states = new StateEntry[capacity];
  for (size_t i = 0; i < s.nstates; ++i) states[i] = s.states[i];
  delete[] s.states;
  s.states = states;
  s.capacity = capacity;
}

// The state of a thread: reused when it already has one, built otherwise. A thread whose state was
// released without its help (see release_locked) gets one again, taking back its own entry if it is
// still there or a gap otherwise.
inline State* state_for_thread_locked(Storage& s, const std::thread::id& id) {
  State* existing = nullptr;
  size_t slot = find_state_locked(s, id, &existing);
  if (existing != nullptr) return existing;
  reserve_locked(s, slot + 1);
  if (slot == s.nstates) {
    s.states[s.nstates++] = StateEntry{};
  }
  s.states[slot].owner = id;
  s.states[slot].state = new State();
  return s.states[slot].state;
}

// The resources of the library, destroyed. Idempotent, and safe from any thread: a thread that calls the
// library later rebuilds what it needs.
inline void release_locked() {
  Storage& s = g_storage;
  for (size_t i = 0; i < s.nstates; ++i)
    if (s.states[i].state != nullptr) delete s.states[i].state;
  delete[] s.states;
  s.states = nullptr;
  s.nstates = 0;
  s.capacity = 0;
  if (s.table != nullptr) {
    delete s.table;
    s.table = nullptr;
  }
}

// The slots of the calling thread's state and of the table. They are plain pointers, written only by
// the thread that reads them: a thread created by any API is born with the slots empty, and the
// library, never the thread's exit, decides when the state a slot points to dies. The magic of the
// pointed-to objects tells a slot whose objects were released apart from a live one.
inline thread_local State* g_state_slot = nullptr;
inline thread_local const Table* g_table_slot = nullptr;

// The slots, both pointing at objects the library still holds.
inline bool slots_usable() {
  return g_state_slot != nullptr && g_state_slot->magic == PROBE_MAGIC && g_table_slot != nullptr &&
         g_table_slot->magic == PROBE_MAGIC;
}

}  // namespace detail

// On the common path the state and the table are at hand and no lock is taken: the state is used by
// the calling thread alone, and the table is read-only. The lock is taken when the calling thread
// builds its state, or when the slots are not trustworthy because the library released its resources
// without the thread's help.
inline long compute(long x) {
  if (detail::slots_usable()) return detail::compute_with(detail::g_state_slot, detail::g_table_slot, x);
  const Table* table;
  State* state;
  {
    detail::Storage& s = detail::g_storage;
    std::lock_guard<std::mutex> lock(s.mutex);
    table = detail::table_locked();
    state = detail::state_for_thread_locked(s, std::this_thread::get_id());
  }
  detail::g_state_slot = state;
  detail::g_table_slot = table;
  return detail::compute_with(state, table, x);
}

inline void shutdown() {
  detail::Storage& s = detail::g_storage;
  std::lock_guard<std::mutex> lock(s.mutex);
  detail::release_locked();
}

}  // namespace numkit

#endif
