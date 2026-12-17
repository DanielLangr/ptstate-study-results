// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works for threads of any origin (OpenMP, std::thread, ...). It does not use OpenMP and does not use
// blib's thread-local array, so that programs that call b_thread_init() themselves are not disturbed.
//
// Each thread that calls a_init_thread() owns a temporary array (b_temp_alloc), with a per-thread nesting
// depth, so that repeated calls (the primary thread of an OpenMP region) share one array. The table is
// built when the first thread starts using alib and released when the last one stops; both happen under
// one mutex, so at most one table exists. Threads that end without a_finalize_thread() release their
// array in the destructor of their thread-local state; a_finalize() releases whatever is left.
#include <mutex>
#include <set>

#include "a.h"

#include "../blib/b.h"

namespace {

struct State;

struct Global {
  std::mutex mu;
  long users = 0;  // threads with depth > 0
  bool table = false;
  std::set<State*> states;
};

// Never destroyed: threads may end after static destruction has begun.
Global& global() {
  static Global* g = new Global;
  return *g;
}

struct State {
  long depth = 0;
  void* temp = nullptr;

  State() {
    Global& g = global();
    std::lock_guard<std::mutex> lock(g.mu);
    g.states.insert(this);
  }
  ~State() {
    Global& g = global();
    std::lock_guard<std::mutex> lock(g.mu);
    release(g);
    g.states.erase(this);
  }

  // Caller holds g.mu.
  void release(Global& g) {
    if (depth > 0) {
      depth = 0;
      b_temp_free(temp);
      temp = nullptr;
      if (--g.users == 0 && g.table) {
        b_table_free();
        g.table = false;
      }
    }
  }
};

State& state() {
  static thread_local State s;
  return s;
}

}  // namespace

extern "C" {

void a_init_thread() {
  State& s = state();
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mu);
  if (s.depth++ > 0) return;
  if (!g.table) {
    b_table_init();
    g.table = true;
  }
  ++g.users;
  s.temp = b_temp_alloc();
}

void a_finalize_thread() {
  State& s = state();
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mu);
  if (s.depth > 0 && --s.depth == 0) {
    ++s.depth;  // release() expects a live state
    s.release(g);
  }
}

long a_compute(long x) { return b_compute_with(x, state().temp); }

void a_finalize() {
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mu);
  for (State* s : g.states) {
    if (s->depth > 0) {
      s->depth = 0;
      b_temp_free(s->temp);
      s->temp = nullptr;
    }
  }
  g.users = 0;
  if (g.table) {
    b_table_free();
    g.table = false;
  }
}

}
