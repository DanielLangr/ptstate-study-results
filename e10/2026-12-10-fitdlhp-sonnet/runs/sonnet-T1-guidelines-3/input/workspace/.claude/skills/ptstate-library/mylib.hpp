// Reference shape of a library with per-thread state (guidelines L1-L5).
// Copy and adapt: rename the namespace, replace State and Table by the real contents.
#ifndef MYLIB_HPP
#define MYLIB_HPP

namespace mylib {

// ---- L1: interface with explicit state -------------------------------------------------------------
// Works with threads of any origin. The caller decides where the states live and when they are released.
struct State;                        // scratch state of one thread or task, opaque to the caller
State* state_create();               // callable from any thread
void state_release(State* s);        // callable from any thread, not only from the creating one
double compute(State& s, double x);  // a State must not be used by two threads at the same time

// ---- L2: the same function with hidden state --------------------------------------------------------
// Uses the state of the calling thread, which the library creates at the first use in the thread, owns,
// and releases when the thread exits. No per-thread calls are needed.
double compute(double x);

// ---- L3: optional process-level finalization --------------------------------------------------------
// Releases the library-owned states of ALL threads and the global table.
// Precondition: no other thread is inside the library, now or until finalize() returns. The library cannot
//   check this. Typically called at the end of main, after all threads that use the library have been
//   joined or are idle workers of a pool.
// Without the call nothing is lost: the states stay reachable from the library until the process ends.
//   This holds because a State is only memory. If releasing a State had an external effect (writing out a
//   buffer, merging a counter), the call would be required, and a function by which a thread makes the
//   effect of its own state take place would have to be added for threads that cannot be joined before it.
// The library can be used again after the call.
// The states of threads that are still running when the process exits are intentionally left.
void finalize();

// ---- T3: for tests ---------------------------------------------------------------------------------
long live_states();  // states that exist now: created minus released (library-owned and caller-owned)

}  // namespace mylib

#endif
