/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

double fabs(double x)
{
	return __dbl_from_bits(__dbl_bits(x) & 0x7fffffffffffffffULL);
}

float fabsf(float x)
{
	return __flt_from_bits(__flt_bits(x) & 0x7fffffffU);
}

double copysign(double x, double y)
{
	uint64_t u = __dbl_bits(x) & 0x7fffffffffffffffULL;
	uint64_t s = __dbl_bits(y) & 0x8000000000000000ULL;

	return __dbl_from_bits(u | s);
}

float copysignf(float x, float y)
{
	uint32_t u = __flt_bits(x) & 0x7fffffffU;
	uint32_t s = __flt_bits(y) & 0x80000000U;

	return __flt_from_bits(u | s);
}

double sqrt(double x)
{
	double r;

	if (isnan(x))
		return x;
	if (x < 0.0)
		return NAN;
	if (x == 0.0)
		return x;
	__asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
	return r;
}

float sqrtf(float x)
{
	float r;

	if (isnan(x))
		return x;
	if (x < 0.0f)
		return NAN;
	if (x == 0.0f)
		return x;
	__asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
	return r;
}

double cbrt(double x)
{
	double a, r;
	int neg = 0;

	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if (x < 0) {
		neg = 1;
		x = -x;
	}
	/* Newton iteration from a bit-based initial estimate. */
	r = __dbl_from_bits((__dbl_bits(x) / 3) + 0x2a9f7893a0000000ULL);
	if (r <= 0.0)
		r = 1.0;
	for (int i = 0; i < 8; i++)
		r = (2.0 * r + x / (r * r)) / 3.0;
	(void)a;
	return neg ? -r : r;
}

double fmod(double x, double y)
{
	long double lx = x, ly = y, r;
	uint16_t sw = 0;

	if (isnan(x) || isnan(y) || isinf(x) || y == 0.0)
		return NAN;
	if (isinf(y) || x == 0.0)
		return x;
	for (int i = 0; i < 2000; i++) {
		__asm__ volatile(
			"fldt %2\n\t"
			"fldt %3\n\t"
			"fprem\n\t"
			"fnstsw %%ax\n\t"
			"fstpt %0\n\t"
			"fstp %%st(0)\n\t"
			: "=m"(r), "=a"(sw)
			: "m"(ly), "m"(lx)
			: "cc");
		lx = r;
		if (!(sw & 0x400))
			break;
	}
	return (double)r;
}

float fmodf(float x, float y)
{
	return (float)fmod((double)x, (double)y);
}

double remainder(double x, double y)
{
	long double lx = x, ly = y, r;
	uint16_t sw = 0;

	if (isnan(x) || isnan(y) || isinf(x) || y == 0.0)
		return NAN;
	if (isinf(y) || x == 0.0)
		return x;
	for (int i = 0; i < 2000; i++) {
		__asm__ volatile(
			"fldt %2\n\t"
			"fldt %3\n\t"
			"fprem1\n\t"
			"fnstsw %%ax\n\t"
			"fstpt %0\n\t"
			"fstp %%st(0)\n\t"
			: "=m"(r), "=a"(sw)
			: "m"(ly), "m"(lx)
			: "cc");
		lx = r;
		if (!(sw & 0x400))
			break;
	}
	return (double)r;
}

float remainderf(float x, float y)
{
	return (float)remainder((double)x, (double)y);
}

double remquo(double x, double y, int *quo)
{
	double q = (double)(long long)(x / y);
	double r;

	if (quo)
		*quo = (int)((long long)q & 0x7fffffff);
	r = x - q * y;
	if (fabs(r) >= fabs(y) / 2.0) {
		r -= copysign(fabs(y), r);
		if (quo)
			*quo += (r < 0) ? 1 : -1;
	}
	return r;
}

double frexp(double x, int *exp)
{
	uint64_t u = __dbl_bits(x);
	int e = (int)((u >> 52) & 0x7ff);

	if (exp)
		*exp = 0;
	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if (e == 0) {
		x *= 9007199254740992.0;
		u = __dbl_bits(x);
		e = (int)((u >> 52) & 0x7ff);
		if (exp)
			*exp = -53;
	}
	if (exp)
		*exp += e - 1022;
	u = (u & 0x800fffffffffffffULL) | (1022ULL << 52);
	return __dbl_from_bits(u);
}

float frexpf(float x, int *exp)
{
	return (float)frexp((double)x, exp);
}

long double __ld_ldexp(long double x, long long n)
{
	long double r;

	if (n > 16000)
		n = 16000;
	if (n < -16000)
		n = -16000;
	__asm__ volatile(
		"fildq %2\n\t"
		"fldt %1\n\t"
		"fscale\n\t"
		"fstpt %0\n\t"
		"fstp %%st(0)\n\t"
		: "=m"(r)
		: "m"(x), "m"(n)
		: "st", "st(1)");
	return r;
}

double ldexp(double x, int exp)
{
	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	return (double)__ld_ldexp((long double)x, exp);
}

float ldexpf(float x, int exp)
{
	return (float)ldexp((double)x, exp);
}

double scalbn(double x, int n)
{
	return ldexp(x, n);
}

float scalbnf(float x, int n)
{
	return (float)scalbn((double)x, n);
}

double scalbln(double x, long n)
{
	return ldexp(x, (int)(n > 100000 ? 100000 : n < -100000 ? -100000 : n));
}

double scalb(double x, double n)
{
	return ldexp(x, (int)n);
}

double modf(double x, double *iptr)
{
	double t = trunc(x);
	double f;

	if (isnan(x)) {
		if (iptr)
			*iptr = x;
		return x;
	}
	if (isinf(x)) {
		if (iptr)
			*iptr = x;
		return copysign(0.0, x);
	}
	f = x - t;
	if (t == 0.0)
		t = copysign(0.0, x);
	if (iptr)
		*iptr = t;
	return f;
}

float modff(float x, float *iptr)
{
	double ip;
	float f = (float)modf((double)x, &ip);

	if (iptr)
		*iptr = (float)ip;
	return f;
}

int ilogb(double x)
{
	int e;

	if (isnan(x))
		return FP_ILOGBNAN;
	if (isinf(x) || x == 0.0)
		return FP_ILOGB0;
	(void)frexp(x, &e);
	return e - 1;
}

int ilogbf(float x)
{
	return ilogb((double)x);
}

double logb(double x)
{
	if (isnan(x))
		return x;
	if (isinf(x))
		return INFINITY;
	if (x == 0.0)
		return -INFINITY;
	return (double)ilogb(x);
}

double nextafter(double x, double y)
{
	uint64_t ux, uy, step;

	if (isnan(x) || isnan(y))
		return NAN;
	if (x == y)
		return y;
	if (x == 0.0)
		return __dbl_from_bits((__dbl_bits(y) & 0x8000000000000000ULL) | 1ULL);
	ux = __dbl_bits(x);
	uy = __dbl_bits(y);
	if ((ux & 0x8000000000000000ULL) != (uy & 0x8000000000000000ULL))
		step = (ux & 0x8000000000000000ULL) ? 1ULL :
		       0x8000000000000001ULL;
	else if (x > 0)
		step = (x < y) ? 1ULL : (uint64_t)-1;
	else
		step = (x < y) ? (uint64_t)-1 : 1ULL;
	return __dbl_from_bits(ux + step);
}

float nextafterf(float x, float y)
{
	uint32_t ux, uy, step;

	if (isnan(x) || isnan(y))
		return NAN;
	if (x == y)
		return y;
	if (x == 0.0f)
		return __flt_from_bits((__flt_bits(y) & 0x80000000U) | 1U);
	ux = __flt_bits(x);
	uy = __flt_bits(y);
	if ((ux & 0x80000000U) != (uy & 0x80000000U))
		step = (ux & 0x80000000U) ? 1U : 0x80000001U;
	else if (x > 0)
		step = (x < y) ? 1U : (uint32_t)-1;
	else
		step = (x < y) ? (uint32_t)-1 : 1U;
	return __flt_from_bits(ux + step);
}

double nan(const char *tagp)
{
	(void)tagp;
	return NAN;
}

float nanf(const char *tagp)
{
	(void)tagp;
	return NAN;
}
