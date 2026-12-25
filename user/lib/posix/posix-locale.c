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
