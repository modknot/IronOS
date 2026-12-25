/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_POSIX_PRINTF_INTERNAL_H
#define _IRONOS_POSIX_PRINTF_INTERNAL_H

#include <stddef.h>

struct printf_out {
	char *buf;
	size_t cap;
	size_t len;
	int fd;
};

void printf_out_c(struct printf_out *o, char c);
void printf_out_repeat(struct printf_out *o, char c, int count);
void printf_emit_float(struct printf_out *o, double value, char conv,
		      int left, int plus, int space, int zero, int alt,
		      int width, int prec, int has_prec);

#endif
