// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Independent of the origin of the threads: each thread that has called a_init_thread() owns a temporary
// array (explicit-state interface of blib, so direct users of blib's per-thread functions are not
// disturbed). The table of blib exists while at least one thread is initialized. Calls nest per thread.
// Arrays of threads that end without a_finalize_thread() are released when the thread ends, or in
// a_finalize().
#include "a.h"

#include <mutex>
#include <unordered_set>

#include "../blib/b.h"

namespace {

struct State {
  int depth = 0;
  void* temp = nullptr;
  ~State();
};

struct Globals {
  std::mutex mu;
  std::unordered_set<State*> live;  // states that hold a temporary array
  long active = 0;                  // number of states with depth > 0
  bool table = false;
};

// Never destroyed: threads may end after static destruction has started.
Globals& G() {
  static Globals* g = new Globals;
  return *g;
}

thread_local State tls;

// Caller holds the mutex.
void release(State* s) {
  if (s->temp != nullptr) {
    b_temp_free(s->temp);
    s->temp = nullptr;
  }
  G().live.erase(s);
  if (s->depth > 0) {
    s->depth = 0;
    Globals& g = G();
    if (--g.active == 0 && g.table) {
      b_table_free();
      g.table = false;
    }
  }
}

State::~State() {
  Globals& g = G();
  std::lock_guard<std::mutex> lk(g.mu);
  release(this);
}

}  // namespace

extern "C" {

void a_init_thread() {
  State* s = &tls;
  if (s->depth++ > 0) return;
  Globals& g = G();
  std::lock_guard<std::mutex> lk(g.mu);
  if (g.active++ == 0 && !g.table) {
    b_table_init();
    g.table = true;
  }
  s->temp = b_temp_alloc();
  g.live.insert(s);
}

void a_finalize_thread() {
  State* s = &tls;
  if (s->depth == 0 || --s->depth > 0) return;
  Globals& g = G();
  std::lock_guard<std::mutex> lk(g.mu);
  s->depth = 1;  // release() accounts for the thread
  release(s);
}

long a_compute(long x) { return b_compute_with(x, tls.temp); }

void a_finalize() {
  Globals& g = G();
  std::lock_guard<std::mutex> lk(g.mu);
  while (!g.live.empty()) release(*g.live.begin());
  if (g.table) {
    b_table_free();
    g.table = false;
  }
  g.active = 0;
}

}
