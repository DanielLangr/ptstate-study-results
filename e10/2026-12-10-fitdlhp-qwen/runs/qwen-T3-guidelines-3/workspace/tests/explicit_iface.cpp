// Checks the explicit-state interface of the engine (L1): a state is created, used, and released from
// different threads, one at a time; the hidden-state interface still works around it.
#include <cassert>
#include <cstdio>
#include <thread>

#include "diag.h"
#include "engine.hpp"

int main() {
  xlib::State* s = engine::state_create();  // callable from any thread; fills the table of xlib
  assert(engine::compute(s, 41) == 83);
  {  // the state is used from another thread, never by two threads at the same time
    std::thread t([&] {
      assert(engine::compute(s, 7) == 15);
    });
    t.join();
  }
  {  // released from yet another thread
    std::thread t([&] { engine::state_release(s); });
    t.join();
  }
  assert(xlib_diag_states_alive() == 0);  // caller-owned: not touched by the hidden-state management
  assert(engine::evaluate(3) == 7);       // the hidden-state path still works
  assert(xlib_diag_states_alive() == 1);
  engine::shutdown();
  assert(xlib_diag_states_alive() == 0 && xlib_diag_tables_alive() == 0 && xlib_diag_bad_uses() == 0);
  std::puts("explicit_iface: ok");
}
