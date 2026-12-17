// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Each thread that has called a_init_thread() owns a temporary array, built with blib's explicit-state
// interface (never blib's thread-local one, which belongs to programs that use blib directly). Calls
// nest: a thread's array is built by its first a_init_thread() and released by its matching last
// a_finalize_thread(). The table of blib exists while at least one thread holds an array. All state
// changes are serialized by one mutex; a_compute() only reads the calling thread's own array.
// Nothing here depends on OpenMP or on how a thread was created.
#include "a.h"

#include <mutex>
#include <set>

#include "../blib/b.h"

namespace {

struct State {
  void* temp = nullptr;
  long depth = 0;
};

struct Global {
  std::mutex mutex;
  std::set<State*> states;
  long holders = 0;  // number of states with a temporary array; the table exists iff holders > 0
};

// Intentionally leaked, so that it outlives thread-local destructors at program exit.
Global& global() {
  static Global* g = new Global;
  return *g;
}

// Callers hold the mutex.
void release(Global& g, State& s) {
  if (s.temp == nullptr) return;
  b_temp_free(s.temp);
  s.temp = nullptr;
  s.depth = 0;
  if (--g.holders == 0) b_table_free();
}

struct Guard {
  State* state;
  Guard() : state(new State) {
    Global& g = global();
    std::lock_guard<std::mutex> lock(g.mutex);
    g.states.insert(state);
  }
  ~Guard() {  // thread exit without a_finalize_thread()
    Global& g = global();
    {
      std::lock_guard<std::mutex> lock(g.mutex);
      release(g, *state);
      g.states.erase(state);
    }
    delete state;
  }
};

State& self() {
  thread_local Guard guard;
  return *guard.state;
}

}  // namespace

extern "C" {

void a_init_thread() {
  State& s = self();
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  if (s.depth++ > 0) return;
  if (g.holders++ == 0) b_table_init();
  s.temp = b_temp_alloc();
}

void a_finalize_thread() {
  State& s = self();
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  if (s.depth == 0) return;
  if (--s.depth == 0) release(g, s);
}

long a_compute(long x) { return b_compute_with(x, self().temp); }

void a_finalize() {
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  for (State* s : g.states) release(g, *s);
}

}
