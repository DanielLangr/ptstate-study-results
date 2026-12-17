// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include "detail.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

// Stateless interface: the library provides the table and the scratch state itself. Returns the same
// value as the explicit form. The table is shared by all threads (read-only); the state is per-thread, so
// concurrent calls from any threads are safe.
inline long compute(long x) { return detail::compute_with(&detail::state(), &detail::table(), x); }

// Releases what the library holds: the global table and every per-thread state. Programs call it once, at
// their end, when no other thread is using the library (a program that dlopen'd the shared library calls
// it before dlclose); see README.md.
inline void shutdown() { detail::release_all(); }

}  // namespace numkit

#endif
