/* SPDX-License-Identifier: GPL-2.0 */
#include <langinfo.h>
#include <locale.h>
#include <stddef.h>

char *setlocale(int category, const char *locale)
{
	(void)category;
	if (!locale)
		return "C";
	if (!*locale || locale[0] == 'C' || locale[0] == 'P')
		return "C";
	return 0;
}

static struct lconv default_lconv = {
	.decimal_point = ".",
	.thousands_sep = "",
	.grouping = "",
	.int_curr_symbol = "",
	.currency_symbol = "",
	.mon_decimal_point = "",
	.mon_thousands_sep = "",
	.mon_grouping = "",
	.positive_sign = "",
	.negative_sign = "",
	.int_frac_digits = 0,
	.frac_digits = 0,
	.p_cs_precedes = 0,
	.p_sep_by_space = 0,
	.n_cs_precedes = 0,
	.n_sep_by_space = 0,
	.p_sign_posn = 0,
	.n_sign_posn = 0,
};

struct lconv *localeconv(void)
{
	return &default_lconv;
}

char *nl_langinfo(int item)
{
	switch (item) {
	case CODESET: return "UTF-8";
	case D_T_FMT: return "%a %b %e %H:%M:%S %Y";
	case D_FMT: return "%m/%d/%y";
	case T_FMT: return "%H:%M:%S";
	case AM_STR: return "AM";
	case PM_STR: return "PM";
	default: return "";
	}
}

#include <stdlib.h>
#include <string.h>

struct __posix_locale {
	int mask;
	char name[32];
};

locale_t newlocale(int mask, const char *name, locale_t base)
{
	locale_t loc = base;

	if (!loc) {
		loc = calloc(1, sizeof(*loc));
		if (!loc)
			return 0;
	}
	loc->mask = mask;
	if (name) {
		size_t n = strlen(name);

		if (n >= sizeof(loc->name))
			n = sizeof(loc->name) - 1;
		memcpy(loc->name, name, n);
		loc->name[n] = 0;
	} else {
		loc->name[0] = 0;
	}
	return loc;
}

locale_t duplocale(locale_t loc)
{
	locale_t n;

	if (!loc || loc == LC_GLOBAL_LOCALE)
		return 0;
	n = calloc(1, sizeof(*n));
	if (!n)
		return 0;
	*n = *loc;
	return n;
}

void freelocale(locale_t loc)
{
	if (loc && loc != LC_GLOBAL_LOCALE)
		free(loc);
}

locale_t uselocale(locale_t loc)
{
	static locale_t current;

	if (loc == 0)
		return current;
	{
		locale_t old = current;

		current = loc;
		return old;
	}
}
