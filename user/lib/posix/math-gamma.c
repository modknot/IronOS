/* SPDX-License-Identifier: GPL-2.0 */
#include "math-internal.h"
#include <math.h>

static const double lanczos[] = {
	0.99999999999980993,
	676.5203681218851,
	-1259.1392167224028,
	771.32342877765313,
	-176.61502916214059,
	12.507343278686905,
	-0.13857109526572012,
	9.9843695780195716e-6,
	1.5056327351493116e-7,
};

static double lgamma_pos(double x)
{
	double z = x - 1.0;
	double a = lanczos[0];
	double t, r;

	for (int i = 1; i < 9; i++)
		a += lanczos[i] / (z + i);
	t = z + 7.5;
	r = 0.5 * log(2.0 * M_PI) + (z + 0.5) * log(t) - t + log(a);
	return r;
}

static int neg_integer(double x)
{
	return x < 0.0 && isfinite(x) && trunc(x) == x;
}

double lgamma(double x)
{
	if (isnan(x))
		return x;
	if (isinf(x))
		return INFINITY;
	if (x <= 0.0) {
		if (x == 0.0 || neg_integer(x))
			return INFINITY;
		/* Reflection: lgamma(x) = log(pi / |sin(pi x)|) - lgamma(1-x) */
		return log(M_PI / fabs(sin(M_PI * x))) - lgamma_pos(1.0 - x);
	}
	return lgamma_pos(x);
}

double tgamma(double x)
{
	double r;

	if (isnan(x))
		return x;
	if (x == INFINITY)
		return INFINITY;
	if (x == 0.0)
		return copysign(INFINITY, x);
	if (x < 0.0 && neg_integer(x))
		return NAN;
	if (x < 0.5) {
		/* gamma(x) = pi / (sin(pi x) * gamma(1-x)) */
		double s = sin(M_PI * x);
		double g = tgamma(1.0 - x);

		return M_PI / (s * g);
	}
	if (x > 171.624)
		return INFINITY;
	r = exp(lgamma_pos(x));
	return r;
}

float tgammaf(float x)
{
	return (float)tgamma((double)x);
}

float lgammaf(float x)
{
	return (float)lgamma((double)x);
}

double erf(double x)
{
	double ax = fabs(x);
	double t, tau, y;

	if (isnan(x))
		return x;
	if (isinf(x))
		return copysign(1.0, x);
	if (ax < 0.0001)
		return 1.1283791670955125739 * x;
	t = 1.0 / (1.0 + 0.5 * ax);
	tau = t * exp(-ax * ax - 1.26551223 +
		      t * (1.00002368 +
		      t * (0.37409196 +
		      t * (0.09678418 +
		      t * (-0.18628806 +
		      t * (0.27886807 +
		      t * (-1.13520398 +
		      t * (1.48851587 +
		      t * (-0.82215223 +
		      t * 0.17087277)))))))));
	y = 1.0 - tau;
	return copysign(y, x);
}

double erfc(double x)
{
	double ax = fabs(x);
	double t, tau;

	if (isnan(x))
		return x;
	if (x == INFINITY)
		return 0.0;
	if (x == -INFINITY)
		return 2.0;
	t = 1.0 / (1.0 + 0.5 * ax);
	tau = t * exp(-ax * ax - 1.26551223 +
		      t * (1.00002368 +
		      t * (0.37409196 +
		      t * (0.09678418 +
		      t * (-0.18628806 +
		      t * (0.27886807 +
		      t * (-1.13520398 +
		      t * (1.48851587 +
		      t * (-0.82215223 +
		      t * 0.17087277)))))))));
	return x >= 0.0 ? tau : 2.0 - tau;
}
