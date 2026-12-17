// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// alib owns the temporary arrays of blib through the explicit-state interface of blib
// (b_temp_alloc/b_temp_free/b_compute_with) and never touches the per-thread state of blib itself, so a
// program that also uses blib directly (b_thread_init/b_compute/b_thread_free) does not interfere with
// alib. The table of blib is built once, at first use, under a lock, and released only by a_finalize().
// No exported function contains an OpenMP construct or a non-idempotent global initialization: the
// callers may be threads of any origin (OpenMP, std::thread, pthreads, a pool), and the per-thread
// functions are idempotent.
#include "a.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

// The per-thread state of alib: one temporary array of blib, managed through the explicit-state
// interface (P2). The contents of an array do not affect results, so a state that is released and
// created again is always a correct replacement.
using State = void*;
State new_state() { return b_temp_alloc(); }
void delete_state(State s) { b_temp_free(s); }

// why a registry: every state stays reachable from alib, so one thread can release the states of all
// threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of the table of blib
  std::unordered_set<State> states;
  bool table = false;  // the table of blib exists
};
Registry& registry() {
  static Registry* r = new Registry;  // never destroyed (L5)
  return *r;
}

// why a generation counter: a_finalize() releases the states of all threads, and their addresses may be
// reused by new states; the counter tells the slots of the other threads that their state is gone, so
// they create new ones, which makes the library usable again after a_finalize() (L2, L3).
std::atomic<long> generation{0};

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2); and constant
// initialization: no initialization code on access (L9).
struct Slot {
  State state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4). It holds no pointer; the state
// is reached through the slot.
struct Owner {
  ~Owner() {
    State s = slot.state;
    if (s == nullptr) return;
    long g = slot.gen;
    slot.state = nullptr;  // a later use in this thread creates a new state
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by a_finalize(), and
    // its address may belong to a newer state of another thread by now; the erase check: if a_finalize()
    // already removed it, it must not be deleted a second time.
    if (g == generation.load(std::memory_order_relaxed) && r.states.erase(s) != 0) delete_state(s);
  }
};

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
// Creates the state at first use in the thread, or after a_finalize().
State own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after a_finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // The table of blib must exist during every computation (b.h) and at most one table may exist: it is
    // built once, at first use, under the lock that serializes the creation with the release in
    // a_finalize() -- never once per thread, and never in an OpenMP single (L6).
    if (!r.table) {
      b_table_init();
      r.table = true;
    }
    State s = new_state();
    r.states.insert(s);
    slot = {s, generation.load(std::memory_order_acquire)};
  }
  return slot.state;
}

}  // namespace

extern "C" {

// a_init_thread(): makes the state of the calling thread exist. Idempotent: a second call in an
// initialized thread, e.g., in the primary thread of a team that was initialized in the sequential part,
// is a no-op and loses no state (L6). No OpenMP construct.
void a_init_thread() { (void)own_state(); }

// a_finalize_thread(): releases the state of the calling thread. Idempotent: a no-op if the thread has no
// state, in particular if it was never initialized or already released. No OpenMP construct.
void a_finalize_thread() {
  State s = slot.state;
  if (s == nullptr) return;
  long g = slot.gen;
  slot.state = nullptr;
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  // why the generation check: a state of an earlier generation has been released by a_finalize(), and
  // its address may belong to a newer state of another thread by now; the erase check: if a_finalize()
  // already removed it, it must not be deleted a second time.
  if (g == generation.load(std::memory_order_relaxed) && r.states.erase(s) != 0) delete_state(s);
}

long a_compute(long x) { return b_compute_with(x, own_state()); }

// a_finalize(): releases the states of all threads and the table of blib.
// Precondition: no other thread is inside alib, now or until a_finalize() returns; alib cannot check
// this. Call it at the end of the program, when all threads that use alib have ended or are idle workers
// of a runtime. The library can be used again after the call: the states and the table are created again
// at first use. The states of threads that are still running when the process exits are intentionally
// left; releasing them is only memory, so nothing is lost (L3).
void a_finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State s : r.states) delete_state(s);
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // a_finalize() safe while another thread is inside the library (L3).
  generation.fetch_add(1, std::memory_order_acq_rel);
  if (r.table) {
    r.table = false;
    b_table_free();
  }
}

}  // extern "C"
