// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "runtime.hpp"
#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Interface without explicit state: the library provides the table and the scratch state (one per
// calling thread) and returns the same value as compute(State&, const Table&, long). The table is
// built at the first call, as are the states of the threads that call it; shutdown releases what
// the library holds. See runtime.hpp.
inline long compute(long x) { return detail::compute_impl(x); }

// Releases what the library holds: the table and the states of all threads (see runtime.hpp).
// Programs call it once, at their end (see README.md). It is idempotent; a call to compute after
// it rebuilds everything that was released.
inline void shutdown() { detail::teardown(detail::reg()); }

}  // namespace numkit

#endif
