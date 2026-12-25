/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

long double __ld_rem2pi(long double x)
{
	long double two_pi, r;
	uint16_t sw = 0;

	__asm__("fldpi\n\tfadd %%st(0), %%st(0)\n\tfstpt %0" : "=m"(two_pi));
	for (int i = 0; i < 4000; i++) {
		__asm__ volatile(
			"fldt %2\n\t"
			"fldt %3\n\t"
			"fprem1\n\t"
			"fnstsw %%ax\n\t"
			"fstpt %0\n\t"
			"fstp %%st(0)\n\t"
			: "=m"(r), "=a"(sw)
			: "m"(two_pi), "m"(x)
			: "cc");
		x = r;
		if (!(sw & 0x400))
			break;
	}
	return r;
}

long double __ld_sin(long double x)
{
	long double r;

	__asm__ volatile(
		"fldt %1\n\t"
		"fsin\n\t"
		"fstpt %0\n\t"
		: "=m"(r)
		: "m"(x)
		: "st");
	return r;
}

long double __ld_cos(long double x)
{
	long double r;

	__asm__ volatile(
		"fldt %1\n\t"
		"fcos\n\t"
		"fstpt %0\n\t"
		: "=m"(r)
		: "m"(x)
		: "st");
	return r;
}

long double __ld_tan(long double x)
{
	long double r;

	__asm__ volatile(
		"fldt %1\n\t"
		"fptan\n\t"
		"fstp %%st(0)\n\t"
		"fstpt %0\n\t"
		: "=m"(r)
		: "m"(x)
		: "st", "st(1)");
	return r;
}

long double __ld_atan2(long double y, long double x)
{
	long double r;

	__asm__ volatile(
		"fldt %1\n\t"
		"fldt %2\n\t"
		"fpatan\n\t"
		"fstpt %0\n\t"
		: "=m"(r)
		: "m"(y), "m"(x)
		: "st", "st(1)");
	return r;
}

double sin(double x)
{
	if (isnan(x) || isinf(x))
		return NAN;
	if (x == 0.0)
		return x;
	return (double)__ld_sin(__ld_rem2pi((long double)x));
}

float sinf(float x)
{
	return (float)sin((double)x);
}

double cos(double x)
{
	if (isnan(x) || isinf(x))
		return NAN;
	if (x == 0.0)
		return 1.0;
	return (double)__ld_cos(__ld_rem2pi((long double)x));
}

float cosf(float x)
{
	return (float)cos((double)x);
}

double tan(double x)
{
	if (isnan(x) || isinf(x))
		return NAN;
	if (x == 0.0)
		return x;
	return (double)__ld_tan(__ld_rem2pi((long double)x));
}

float tanf(float x)
{
	return (float)tan((double)x);
}

double atan(double x)
{
	if (isnan(x))
		return x;
	if (isinf(x))
		return copysign(M_PI_2, x);
	if (x == 0.0)
		return x;
	return (double)__ld_atan2((long double)x, 1.0L);
}

float atanf(float x)
{
	return (float)atan((double)x);
}

double atan2(double y, double x)
{
	if (isnan(x) || isnan(y))
		return NAN;
	if (y == 0.0) {
		if (signbit(x))
			return copysign(M_PI, y);
		return y;
	}
	if (x == 0.0)
		return copysign(M_PI_2, y);
	if (isinf(y) || isinf(x)) {
		if (isinf(x) && isinf(y))
			return copysign(signbit(x) ? 3.0 * M_PI_4 : M_PI_4, y);
		return copysign(signbit(x) ? M_PI : M_PI_2, y);
	}
	return (double)__ld_atan2((long double)y, (long double)x);
}

float atan2f(float y, float x)
{
	return (float)atan2((double)y, (double)x);
}

double asin(double x)
{
	if (isnan(x))
		return x;
	if (x > 1.0 || x < -1.0)
		return NAN;
	if (x == 1.0)
		return M_PI_2;
	if (x == -1.0)
		return -M_PI_2;
	if (x == 0.0)
		return x;
	return atan2(x, sqrt((1.0 - x) * (1.0 + x)));
}

float asinf(float x)
{
	return (float)asin((double)x);
}

double acos(double x)
{
	if (isnan(x))
		return x;
	if (x > 1.0 || x < -1.0)
		return NAN;
	if (x == 1.0)
		return 0.0;
	if (x == -1.0)
		return M_PI;
	if (x == 0.0)
		return M_PI_2;
	return atan2(sqrt((1.0 - x) * (1.0 + x)), x);
}

float acosf(float x)
{
	return (float)acos((double)x);
}
