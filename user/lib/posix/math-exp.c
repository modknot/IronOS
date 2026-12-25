/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

long double __ld_exp(long double x)
{
	long double y, f, r;
	long long k;

	if (isnan(x))
		return x;
	if (x > 11356.0L)
		return __builtin_huge_vall();
	if (x < -11400.0L)
		return 0.0L;
	y = x * 1.442695040888963407359924681001892137L;
	k = (long long)(y >= 0 ? y + 0.5L : y - 0.5L);
	f = y - (long double)k;
	if (f < -1.0L)
		f = -1.0L;
	if (f > 1.0L)
		f = 1.0L;
	__asm__ volatile(
		"fildq %2\n\t"
		"fldt %1\n\t"
		"f2xm1\n\t"
		"fld1\n\t"
		"faddp %%st, %%st(1)\n\t"
		"fscale\n\t"
		"fstpt %0\n\t"
		"fstp %%st(0)\n\t"
		: "=m"(r)
		: "m"(f), "m"(k)
		: "st", "st(1)", "st(2)");
	return r;
}

long double __ld_log(long double x)
{
	long double t = x - 1.0L, r;

	if (t > -0.25L && t < 0.25L) {
		__asm__ volatile(
			"fldln2\n\t"
			"fldt %1\n\t"
			"fyl2xp1\n\t"
			"fstpt %0\n\t"
			: "=m"(r)
			: "m"(t)
			: "st", "st(1)");
	} else {
		__asm__ volatile(
			"fldln2\n\t"
			"fldt %1\n\t"
			"fyl2x\n\t"
			"fstpt %0\n\t"
			: "=m"(r)
			: "m"(x)
			: "st", "st(1)");
	}
	return r;
}

long double __ld_log1p(long double x)
{
	long double r;

	if (x <= -1.0L)
		return -__builtin_huge_vall();
	if (x > 0.25L || x < -0.25L)
		return __ld_log(1.0L + x);
	__asm__ volatile(
		"fldln2\n\t"
		"fldt %1\n\t"
		"fyl2xp1\n\t"
		"fstpt %0\n\t"
		: "=m"(r)
		: "m"(x)
		: "st", "st(1)");
	return r;
}

double exp(double x)
{
	if (isnan(x))
		return x;
	if (x > 709.782712893384)
		return INFINITY;
	if (x < -745.1332191019412)
		return 0.0;
	return (double)__ld_exp((long double)x);
}

float expf(float x)
{
	return (float)exp((double)x);
}

double exp2(double x)
{
	if (isnan(x))
		return x;
	if (x > 1024.0)
		return INFINITY;
	if (x < -1075.0)
		return 0.0;
	return (double)__ld_exp((long double)x * 0.693147180559945309417232121458176568L);
}

float exp2f(float x)
{
	return (float)exp2((double)x);
}

double exp10(double x)
{
	return exp(x * 2.30258509299404568402);
}

double expm1(double x)
{
	if (isnan(x))
		return x;
	if (x == 0.0)
		return x;
	if (x > 709.782712893384)
		return INFINITY;
	if (x < -37.0)
		return -1.0;
	if (fabs(x) < 1e-5)
		return x + 0.5 * x * x + x * x * x / 6.0;
	return (double)(__ld_exp((long double)x) - 1.0L);
}

float expm1f(float x)
{
	return (float)expm1((double)x);
}

double log(double x)
{
	if (isnan(x))
		return x;
	if (x < 0.0)
		return NAN;
	if (x == 0.0)
		return -INFINITY;
	if (isinf(x))
		return INFINITY;
	return (double)__ld_log((long double)x);
}

float logf(float x)
{
	return (float)log((double)x);
}

double log2(double x)
{
	if (isnan(x))
		return x;
	if (x < 0.0)
		return NAN;
	if (x == 0.0)
		return -INFINITY;
	if (isinf(x))
		return INFINITY;
	return (double)(__ld_log((long double)x) / 0.693147180559945309417232121458176568L);
}

float log2f(float x)
{
	return (float)log2((double)x);
}

double log10(double x)
{
	if (isnan(x))
		return x;
	if (x < 0.0)
		return NAN;
	if (x == 0.0)
		return -INFINITY;
	if (isinf(x))
		return INFINITY;
	return (double)(__ld_log((long double)x) / 2.302585092994045684017991454684364208L);
}

float log10f(float x)
{
	return (float)log10((double)x);
}

double log1p(double x)
{
	if (isnan(x))
		return x;
	if (x < -1.0)
		return NAN;
	if (x == -1.0)
		return -INFINITY;
	if (isinf(x))
		return INFINITY;
	return (double)__ld_log1p((long double)x);
}

float log1pf(float x)
{
	return (float)log1p((double)x);
}

static int is_integer(double y)
{
	return isfinite(y) && trunc(y) == y;
}

double pow(double x, double y)
{
	long double lx, ly, r;

	if (y == 0.0 || x == 1.0)
		return 1.0;
	if (isnan(x) || isnan(y))
		return NAN;
	if (x == 0.0) {
		int odd = is_integer(y) && fabs(fmod(y, 2.0)) == 1.0;

		if (signbit(x) && odd)
			return (y < 0) ? -INFINITY : -0.0;
		return (y < 0) ? INFINITY : 0.0;
	}
	if (isinf(y)) {
		double ax = fabs(x);

		if (ax == 1.0)
			return 1.0;
		if ((ax > 1.0) == (y > 0.0))
			return INFINITY;
		return 0.0;
	}
	if (isinf(x)) {
		int odd = is_integer(y) && fabs(fmod(y, 2.0)) == 1.0;
		double r2;

		if (x < 0.0 && !is_integer(y))
			return NAN;
		r2 = (y > 0.0) ? INFINITY : 0.0;
		if (x < 0.0 && odd)
			return (y > 0.0) ? -INFINITY : -0.0;
		return r2;
	}
	if (x < 0.0) {
		if (!is_integer(y))
			return NAN;
		lx = -((long double)x);
		ly = (long double)y;
		r = __ld_exp(ly * __ld_log(lx));
		if (fabs(fmod(y, 2.0)) == 1.0)
			r = -r;
	} else {
		lx = (long double)x;
		ly = (long double)y;
		r = __ld_exp(ly * __ld_log(lx));
	}
	if (r > 1.7976931348623157e308L)
		return INFINITY;
	if (r < -1.7976931348623157e308L)
		return -INFINITY;
	return (double)r;
}

float powf(float x, float y)
{
	return (float)pow((double)x, (double)y);
}

double hypot(double x, double y)
{
	double a = fabs(x), b = fabs(y);

	if (isinf(a) || isinf(b))
		return INFINITY;
	if (isnan(a) || isnan(b))
		return NAN;
	if (a < b) {
		double t = a;

		a = b;
		b = t;
	}
	if (a == 0.0)
		return 0.0;
	if (b < a * 1e-10)
		return a;
	{
		long double la = a, lb = b;
		long double s = la * la + lb * lb;
		long double r;

		__asm__ volatile(
			"fldt %1\n\t"
			"fsqrt\n\t"
			"fstpt %0\n\t"
			: "=m"(r)
			: "m"(s)
			: "st");
		return (double)r;
	}
}

float hypotf(float x, float y)
{
	return (float)hypot((double)x, (double)y);
}

double fma(double x, double y, double z)
{
	long double r = (long double)x * (long double)y + (long double)z;

	return (double)r;
}

float fmaf(float x, float y, float z)
{
	return (float)((double)x * (double)y + (double)z);
}
