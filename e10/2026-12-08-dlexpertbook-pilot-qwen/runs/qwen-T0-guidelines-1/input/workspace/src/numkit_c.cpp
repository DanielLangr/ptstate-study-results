// numkit as a shared library: the C interface over the header-only library.
// DO NOT CHANGE THIS FILE. The library is tested with the original copy of it.
#include "numkit/numkit.hpp"

extern "C" {
long numkit_compute(long x) { return numkit::compute(x); }
void numkit_host_thread_begin() { numkit::host_thread_begin(); }
void numkit_host_thread_end() { numkit::host_thread_end(); }
void numkit_host_main_end() { numkit::host_main_end(); }
}
