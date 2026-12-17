// alib: a library built on blib (blib/b.h). Interface and rules: alib/a.h.
//
// Works for threads of any origin (OpenMP of any runtime, std::thread, ...). It uses only blib's
// explicit-state interface, so it does not disturb programs that use blib's per-thread functions.
//
// - Every thread has a nesting count of a_init_thread() calls and, while it is above zero, its own
//   temporary array.
// - The table of blib exists while at least one thread of alib is initialized; it is built by the first
//   and released by the last, under one mutex, so there is never more than one.
// - All state is registered, so that a_finalize() (or the end of a thread) releases what a thread left.
#include <mutex>
#include <set>

#include "a.h"

#include "../blib/b.h"

namespace {

struct ThreadState {
  void* temp = nullptr;
  long depth = 0;
  ~ThreadState();
};

struct Global {
  std::mutex mutex;
  std::set<ThreadState*> states;
  long users = 0;  // threads with depth > 0
};

Global& global() {
  static Global* g = new Global;  // never destroyed: threads may end after static destruction
  return *g;
}

thread_local ThreadState tls;

// Caller holds the mutex.
void release(Global& g, ThreadState& s) {
  if (s.depth > 0) {
    s.depth = 0;
    b_temp_free(s.temp);
    s.temp = nullptr;
    if (--g.users == 0) b_table_free();
  }
}

ThreadState::~ThreadState() {
  if (depth == 0 && temp == nullptr) {
    Global& g = global();
    std::lock_guard<std::mutex> lock(g.mutex);
    g.states.erase(this);
    return;
  }
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  release(g, *this);
  g.states.erase(this);
}

}  // namespace

extern "C" {

void a_init_thread() {
  ThreadState& s = tls;
  if (s.depth++ > 0) return;
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  g.states.insert(&s);
  if (g.users++ == 0) b_table_init();
  s.temp = b_temp_alloc();
}

void a_finalize_thread() {
  ThreadState& s = tls;
  if (s.depth == 0 || --s.depth > 0) return;
  s.depth = 1;  // release() expects an active state
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  release(g, s);
}

long a_compute(long x) { return b_compute_with(x, tls.temp); }

void a_finalize() {
  Global& g = global();
  std::lock_guard<std::mutex> lock(g.mutex);
  for (ThreadState* s : g.states) release(g, *s);
}

}
