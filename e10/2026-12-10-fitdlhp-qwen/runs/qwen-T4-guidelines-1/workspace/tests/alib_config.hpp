// Configuration of scenarios_alib.cpp for alib (alib/a.h): the protocol that alib requires, as a careful
// program would follow it.
#ifndef PTSTATE_TEST_ALIB_CONFIG_HPP
#define PTSTATE_TEST_ALIB_CONFIG_HPP

#include "../alib/a.h"
#include "diag.h"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return a_compute(i) == 2 * i + 1; }

// What the library requires at the start and at the end of every API-level thread.
inline void thread_begin() { a_init_thread(); }
inline void thread_end() { a_finalize_thread(); }

// What the library requires once before its first use, in the main thread.
inline void main_begin() { a_init_thread(); }

// What the program does at the end of main: the main thread's own finalization, then the process-level
// one.
inline void main_end() {
  a_finalize_thread();
  a_finalize();
}

// States that exist now (created minus released): the temporary arrays and the table of blib (T3).
inline long live_states() { return diag_temps_alive() + diag_tables_alive(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
