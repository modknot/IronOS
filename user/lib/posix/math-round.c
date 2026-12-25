/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

double trunc(double x)
{
	uint64_t u = __dbl_bits(x);
	int e = (int)((u >> 52) & 0x7ff) - 1023;
	uint64_t mask;

	if (e >= 52 || e < 0)
		return (e < 0) ? copysign(0.0, x) : x;
	mask = (1ULL << (52 - e)) - 1ULL;
	u &= ~mask;
	return __dbl_from_bits(u);
}

float truncf(float x)
{
	return (float)trunc((double)x);
}

double floor(double x)
{
	double t = trunc(x);
	uint64_t ux = __dbl_bits(x), ut = __dbl_bits(t);

	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if ((ux & 0x8000000000000000ULL) && ut != ux)
		return t - 1.0;
	return t;
}

float floorf(float x)
{
	return (float)floor((double)x);
}

double ceil(double x)
{
	double t = trunc(x);
	uint64_t ux = __dbl_bits(x), ut = __dbl_bits(t);

	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if (!(ux & 0x8000000000000000ULL) && ut != ux)
		return t + 1.0;
	return t;
}

float ceilf(float x)
{
	return (float)ceil((double)x);
}

double rint(double x)
{
	uint64_t u = __dbl_bits(x);
	uint64_t sign = u & 0x8000000000000000ULL;
	int e = (int)((u >> 52) & 0x7ff) - 1023;
	uint64_t frac_bits, half, rest, trunc_u;
	double t, f;

	if (isnan(x) || isinf(x) || x == 0.0 || e >= 52)
		return x;
	if (e < 0) {
		if (e == -1) {
			/* |x| in [0.5, 1) */
			f = fabs(x);
			if (f > 0.5)
				return copysign(1.0, x);
			if (f < 0.5)
				return copysign(0.0, x);
			return copysign(0.0, x); /* ties to even -> 0 */
		}
		return copysign(0.0, x);
	}
	frac_bits = 52 - e;
	half = 1ULL << (frac_bits - 1);
	rest = u & ((1ULL << frac_bits) - 1ULL);
	trunc_u = u & ~((1ULL << frac_bits) - 1ULL);
	if (rest < half)
		return __dbl_from_bits(trunc_u);
	if (rest > half)
		return __dbl_from_bits(trunc_u + (1ULL << frac_bits));
	/* exact halfway: keep even */
	if ((trunc_u >> frac_bits) & 1ULL) {
		trunc_u += 1ULL << frac_bits;
		if (__dbl_bits(floor(x)) == __dbl_bits(x)) {
			/* fallthrough already handled */
		}
	}
	(void)t;
	(void)sign;
	return __dbl_from_bits(trunc_u);
}

float rintf(float x)
{
	return (float)rint((double)x);
}

double nearbyint(double x)
{
	return rint(x);
}

float nearbyintf(float x)
{
	return (float)rint((double)x);
}

double round(double x)
{
	uint64_t u = __dbl_bits(x);
	uint64_t sign = u & 0x8000000000000000ULL;
	int e = (int)((u >> 52) & 0x7ff) - 1023;
	uint64_t frac_bits, half, rest, base_u;
	double ax = fabs(x);

	if (isnan(x) || isinf(x) || x == 0.0 || e >= 52)
		return x;
	if (e < -1)
		return copysign(0.0, x);
	if (e == -1)
		return (ax >= 0.5) ? copysign(1.0, x) : copysign(0.0, x);
	frac_bits = 52 - e;
	half = 1ULL << (frac_bits - 1);
	rest = u & ((1ULL << frac_bits) - 1ULL);
	base_u = u & ~((1ULL << frac_bits) - 1ULL);
	if (rest >= half)
		base_u += 1ULL << frac_bits;
	(void)sign;
	return __dbl_from_bits(base_u);
}

float roundf(float x)
{
	return (float)round((double)x);
}

long lrint(double x)
{
	return (long)rint(x);
}

long long llrint(double x)
{
	return (long long)rint(x);
}

long lround(double x)
{
	return (long)round(x);
}

long long llround(double x)
{
	return (long long)round(x);
}

double fmin(double x, double y)
{
	if (isnan(x))
		return y;
	if (isnan(y))
		return x;
	return x < y ? x : y;
}

double fmax(double x, double y)
{
	if (isnan(x))
		return y;
	if (isnan(y))
		return x;
	return x > y ? x : y;
}

double fdim(double x, double y)
{
	if (isnan(x) || isnan(y))
		return NAN;
	return x > y ? x - y : 0.0;
}

float fminf(float x, float y)
{
	return (float)fmin((double)x, (double)y);
}

float fmaxf(float x, float y)
{
	return (float)fmax((double)x, (double)y);
}

float fdimf(float x, float y)
{
	return (float)fdim((double)x, (double)y);
}
