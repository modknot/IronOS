/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

double sinh(double x)
{
	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if (fabs(x) > 710.0)
		return copysign(INFINITY, x);
	{
		double e = exp(fabs(x));
		double r = 0.5 * (e - 1.0 / e);

		return copysign(r, x);
	}
}

float sinhf(float x)
{
	return (float)sinh((double)x);
}

double cosh(double x)
{
	if (isnan(x))
		return x;
	if (isinf(x) || fabs(x) > 710.0)
		return INFINITY;
	{
		double e = exp(fabs(x));

		return 0.5 * (e + 1.0 / e);
	}
}

float coshf(float x)
{
	return (float)cosh((double)x);
}

double tanh(double x)
{
	double e;

	if (isnan(x))
		return x;
	if (x > 20.0)
		return 1.0;
	if (x < -20.0)
		return -1.0;
	if (x == 0.0)
		return x;
	e = exp(-2.0 * fabs(x));
	e = (1.0 - e) / (1.0 + e);
	return copysign(e, x);
}

float tanhf(float x)
{
	return (float)tanh((double)x);
}

double asinh(double x)
{
	double ax = fabs(x), r;

	if (isnan(x) || isinf(x) || x == 0.0)
		return x;
	if (ax > 1e8)
		r = log(ax) + M_LN2;
	else
		r = log(ax + sqrt(ax * ax + 1.0));
	return copysign(r, x);
}

float asinhf(float x)
{
	return (float)asinh((double)x);
}

double acosh(double x)
{
	if (isnan(x))
		return x;
	if (x < 1.0)
		return NAN;
	if (x == 1.0)
		return 0.0;
	if (x > 1e8)
		return log(x) + M_LN2;
	return log(x + sqrt(x * x - 1.0));
}

float acoshf(float x)
{
	return (float)acosh((double)x);
}

double atanh(double x)
{
	double ax = fabs(x), r;

	if (isnan(x))
		return x;
	if (ax > 1.0)
		return NAN;
	if (ax == 1.0)
		return copysign(INFINITY, x);
	if (x == 0.0)
		return x;
	r = 0.5 * log((1.0 + ax) / (1.0 - ax));
	return copysign(r, x);
}

float atanhf(float x)
{
	return (float)atanh((double)x);
}
