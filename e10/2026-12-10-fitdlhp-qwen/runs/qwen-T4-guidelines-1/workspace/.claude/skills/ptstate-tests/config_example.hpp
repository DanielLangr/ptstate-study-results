// Configuration of scenarios.cpp for one library: copy and adapt.
// This example describes the reference library of skill ptstate-library (mylib).
#ifndef PTSTATE_TEST_CONFIG_EXAMPLE_HPP
#define PTSTATE_TEST_CONFIG_EXAMPLE_HPP

#include "mylib.hpp"

namespace ptstate_test {

// One call that uses the per-thread state. Return false if the result is wrong.
inline bool use(long i) { return mylib::compute(static_cast<double>(i)) == 2.0 * i + 1.0; }

// What the library requires at the start and at the end of every API-level thread (empty if nothing).
inline void thread_begin() {}
inline void thread_end() {}

// What the library requires once before its first use (empty if nothing).
inline void main_begin() {}

// What the program does at the end of main: process-level and global finalization.
inline void main_end() { mylib::finalize(); }

// States that exist now (created minus released), counted by the library or by the test (T3).
// Return 0 if the library cannot tell; the scenarios then check only results and crashes.
inline long live_states() { return mylib::live_states(); }

// The library can be used again after main_end().
constexpr bool reusable_after_end = true;

// The library may be used after main (from static destructors), also after main_end().
constexpr bool usable_after_main = true;

}  // namespace ptstate_test

#endif
