// Adapter over a third-party library that needs per-thread state (guideline P2).
// The program calls the library only through these functions; no per-thread calls anywhere else.
#ifndef XLIB_ADAPTER_HPP
#define XLIB_ADAPTER_HPP

namespace xlib_adapter {

double compute(double x);  // callable from any thread

// Optional. Releases the states of all threads and the global data of the library.
// Precondition: no other thread is inside the adapter (P3). The adapter can be used again afterwards.
void finalize();

}  // namespace xlib_adapter

#endif
