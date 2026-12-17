// Reference implementation of library-owned per-thread state (guidelines L1-L5) in standard C++.
// Copy and adapt. The comments marked "why" give the reason for each element; do not drop an element
// without reading its reason.
#include "mylib.hpp"

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace mylib {

// ---- contents of the example (replace) ---------------------------------------------------------------
namespace {
std::atomic<long> n_states{0};  // T3: lets tests count the states

struct Table {  // global data, read-only after its construction
  std::vector<double> coef;
  Table() : coef(16, 2.0) {}
};
}  // namespace

struct State {  // scratch data of one thread
  std::vector<double> scratch;
  State() : scratch(16) { n_states.fetch_add(1, std::memory_order_relaxed); }
  ~State() { n_states.fetch_sub(1, std::memory_order_relaxed); }
};

// ---- management (keep) -------------------------------------------------------------------------------
namespace {

// why: std::atomic of a trivial type has no destructor, so these two are valid for the whole life of the
// process, also during static destruction and in threads that end late (L5).
std::atomic<long> generation{0};             // incremented by finalize()
std::atomic<const Table*> table{nullptr};    // created at first use, released only by finalize()

// why a registry: every state stays reachable from the library, so one thread can release the states of
// all threads, including those of pool threads that never end (L2, L4).
// why "new" and never deleted: worker threads may end, and run the destructor of Owner, after the static
// objects of the library have been destroyed (L5).
struct Registry {
  std::mutex m;  // protects states, and the creation and release of table
  std::unordered_set<State*> states;
};
Registry& registry() {
  static Registry* r = new Registry;
  return *r;
}

// why a slot without a destructor: it stays usable after the thread_local objects of the thread have been
// destroyed, e.g., when the library is used from a static destructor after main (L2).
struct Slot {
  State* state;
  long gen;
};
thread_local Slot slot = {nullptr, 0};  // constant initialization: no initialization code on access (L9)

// why: releases the state when the OS thread exits. This only saves memory early; nothing depends on it,
// because threads of a runtime may end during process exit or never (L4).
struct Owner {
  ~Owner() {
    if (slot.state == nullptr) return;
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    // why the generation check: a state of an earlier generation has been released by finalize(), and its
    // address may belong to a newer state of another thread by now.
    if (slot.gen == generation.load(std::memory_order_acquire) && r.states.erase(slot.state) != 0)
      delete slot.state;
    slot.state = nullptr;  // a later use in this thread creates a new state
  }
};

const Table& ensure_table() {
  const Table* t = table.load(std::memory_order_acquire);
  if (t == nullptr) {
    std::lock_guard<std::mutex> lock(registry().m);
    t = table.load(std::memory_order_relaxed);
    if (t == nullptr) {
      t = new Table;
      table.store(t, std::memory_order_release);
    }
  }
  return *t;
}

// The state of the calling thread. Fast path: one atomic load and one thread-local read, no lock.
State& own_state() {
  if (slot.state == nullptr || slot.gen != generation.load(std::memory_order_acquire)) {
    // first use in this thread, or first use after finalize()
    thread_local Owner owner;  // constructed here once per thread, destroyed at thread exit
    (void)owner;
    std::unique_ptr<State> s(new State);
    Registry& r = registry();
    std::lock_guard<std::mutex> lock(r.m);
    r.states.insert(s.get());
    slot = {s.release(), generation.load(std::memory_order_acquire)};
  }
  return *slot.state;
}

}  // namespace

// ---- L1 ----------------------------------------------------------------------------------------------
State* state_create() { return new State; }
void state_release(State* s) { delete s; }

double compute(State& s, double x) {
  const Table& t = ensure_table();
  for (std::size_t i = 0; i < s.scratch.size(); ++i) s.scratch[i] = t.coef[i] * x;
  return s.scratch[0] + 1.0;  // 2x + 1
}

// ---- L2 ----------------------------------------------------------------------------------------------
double compute(double x) { return compute(own_state(), x); }

// ---- L3 ----------------------------------------------------------------------------------------------
void finalize() {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.m);
  for (State* s : r.states) delete s;
  r.states.clear();
  // why a generation counter: the slots of the other threads still point to the released states; the
  // counter tells them to create new ones, which makes the library usable again. It does NOT make
  // finalize() safe while another thread is inside the library (L3).
  generation.fetch_add(1, std::memory_order_acq_rel);
  delete table.exchange(nullptr, std::memory_order_acq_rel);
}

// ---- T3 ----------------------------------------------------------------------------------------------
long live_states() { return n_states.load(std::memory_order_relaxed); }

}  // namespace mylib
