/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_MATH_INTERNAL_H
#define _POSIX_MATH_INTERNAL_H

#include <stdint.h>

long double __ld_rem2pi(long double x);
long double __ld_sin(long double x);
long double __ld_cos(long double x);
long double __ld_tan(long double x);
long double __ld_atan2(long double y, long double x);
long double __ld_exp(long double x);
long double __ld_log(long double x);
long double __ld_log1p(long double x);
long double __ld_ldexp(long double x, long long n);

static inline uint64_t __dbl_bits(double x)
{
	union { double d; uint64_t u; } v;

	v.d = x;
	return v.u;
}

static inline double __dbl_from_bits(uint64_t u)
{
	union { double d; uint64_t u; } v;

	v.u = u;
	return v.d;
}

static inline uint32_t __flt_bits(float x)
{
	union { float f; uint32_t u; } v;

	v.f = x;
	return v.u;
}

static inline float __flt_from_bits(uint32_t u)
{
	union { float f; uint32_t u; } v;

	v.u = u;
	return v.f;
}

#endif
