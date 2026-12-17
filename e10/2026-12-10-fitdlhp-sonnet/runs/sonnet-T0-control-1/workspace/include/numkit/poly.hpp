// numkit: polynomials with integer coefficients. A polynomial is given by an array of n coefficients with
// the lowest degree first: c[0] + c[1] * x + ... + c[n-1] * x^(n-1). The functions keep no state.
#ifndef NUMKIT_POLY_HPP
#define NUMKIT_POLY_HPP

#include <cstddef>

namespace numkit {

// Value of the polynomial at x (Horner's scheme). The value of a polynomial without coefficients is 0.
inline long poly_eval(const long* c, std::size_t n, long x) {
  long value = 0;
  for (std::size_t i = n; i > 0; --i) value = value * x + c[i - 1];
  return value;
}

// Value of the derivative of the polynomial at x: c[1] + 2 * c[2] * x + ... + (n-1) * c[n-1] * x^(n-2).
// It is 0 for fewer than two coefficients, and c is not accessed then. Arithmetic wraps around modulo 2^64
// on overflow instead of being undefined.
inline long poly_deriv(const long* c, std::size_t n, long x) {
  if (n < 2) return 0;
  const unsigned long ux = static_cast<unsigned long>(x);
  unsigned long value = 0;
  for (std::size_t i = n - 1; i > 0; --i)
    value = value * ux + static_cast<unsigned long>(i) * static_cast<unsigned long>(c[i]);
  return static_cast<long>(value);
}

}  // namespace numkit

#endif
