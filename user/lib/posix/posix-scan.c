/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct scan_state {
	const char *s;
	size_t pos;
	size_t len;
};

static int scan_get(struct scan_state *st)
{
	if (st->pos >= st->len)
		return EOF;
	return (unsigned char)st->s[st->pos++];
}

static void scan_unget(struct scan_state *st, int c)
{
	if (c != EOF && st->pos > 0)
		st->pos--;
}

static void scan_skip_ws(struct scan_state *st)
{
	for (;;) {
		int c = scan_get(st);

		if (c == EOF || !isspace(c)) {
			scan_unget(st, c);
			return;
		}
	}
}

static void store_int(void *dst, int len, long long value)
{
	switch (len) {
	case -2: *(signed char *)dst = (signed char)value; break;
	case -1: *(short *)dst = (short)value; break;
	case 0: *(int *)dst = (int)value; break;
	case 1: *(long *)dst = (long)value; break;
	case 2: *(long long *)dst = value; break;
	case 3: *(size_t *)dst = (size_t)value; break;
	case 4: *(intmax_t *)dst = (intmax_t)value; break;
	default: *(int *)dst = (int)value; break;
	}
}

static void store_uint(void *dst, int len, unsigned long long value)
{
	switch (len) {
	case -2: *(unsigned char *)dst = (unsigned char)value; break;
	case -1: *(unsigned short *)dst = (unsigned short)value; break;
	case 0: *(unsigned int *)dst = (unsigned int)value; break;
	case 1: *(unsigned long *)dst = (unsigned long)value; break;
	case 2: *(unsigned long long *)dst = value; break;
	case 3: *(size_t *)dst = (size_t)value; break;
	case 4: *(uintmax_t *)dst = (uintmax_t)value; break;
	default: *(unsigned int *)dst = (unsigned int)value; break;
	}
}

static int scan_int(struct scan_state *st, int width, int base, int *neg_out,
		    unsigned long long *out)
{
	int c, count = 0, any = 0, neg = 0;
	unsigned long long acc = 0;
	char buf[64];
	size_t n = 0;

	if (base == 0)
		base = 10;
	do {
		c = scan_get(st);
		if (c == EOF || !isspace(c)) {
			scan_unget(st, c);
			break;
		}
	} while (1);
	c = scan_get(st);
	if (c == '+' || c == '-') {
		neg = c == '-';
		if (width)
			width--;
		count++;
		c = scan_get(st);
	}
	if (base == 0) {
		if (c == '0') {
			buf[n++] = (char)c;
			if (width)
				width--;
			count++;
			c = scan_get(st);
			if (c == 'x' || c == 'X') {
				base = 16;
				buf[n++] = (char)c;
				if (width)
					width--;
				count++;
				c = scan_get(st);
			} else {
				base = 8;
			}
		} else {
			base = 10;
		}
	} else if (base == 16 && c == '0') {
		buf[n++] = (char)c;
		if (width)
			width--;
		count++;
		c = scan_get(st);
		if (c == 'x' || c == 'X') {
			buf[n++] = (char)c;
			if (width)
				width--;
			count++;
			c = scan_get(st);
		}
	}
	while (c != EOF && (!width || width > 0)) {
		int d;

		if (c >= '0' && c <= '9')
			d = c - '0';
		else if (c >= 'a' && c <= 'z')
			d = c - 'a' + 10;
		else if (c >= 'A' && c <= 'Z')
			d = c - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		any = 1;
		if (n < sizeof(buf) - 1)
			buf[n++] = (char)c;
		if (acc <= ULLONG_MAX)
			acc = acc * (unsigned)base + (unsigned)d;
		count++;
		if (width)
			width--;
		c = scan_get(st);
	}
	scan_unget(st, c);
	buf[n] = 0;
	if (!any) {
		if (neg && count == 1)
			st->pos--;
		return 0;
	}
	(void)buf;
	*neg_out = neg;
	*out = acc;
	return count;
}

static int is_in_set(int c, const char *set)
{
	const char *p = set;
	int neg = 0;

	if (*p == '^') {
		neg = 1;
		p++;
	}
	if (*p == ']') {
		if (c == ']')
			return !neg;
		p++;
	}
	for (; *p; p++) {
		if (p[1] == '-' && p[2] && p[2] != ']') {
			if (c >= (unsigned char)p[0] && c <= (unsigned char)p[2])
				return !neg;
			p += 2;
		} else if (c == (unsigned char)*p) {
			return !neg;
		}
	}
	return neg;
}

static int vscan_core(struct scan_state *st, const char *fmt, va_list ap)
{
	int assigned = 0;
	const char *f = fmt;

	while (*f) {
		int c;

		if (isspace((unsigned char)*f)) {
			while (isspace((unsigned char)*f))
				f++;
			scan_skip_ws(st);
			continue;
		}
		if (*f != '%') {
			c = scan_get(st);
			if (c == EOF)
				return assigned ? assigned : EOF;
			if (c != (unsigned char)*f) {
				scan_unget(st, c);
				return assigned;
			}
			f++;
			continue;
		}
		f++;
		if (*f == '%') {
			c = scan_get(st);
			if (c == EOF)
				return assigned ? assigned : EOF;
			if (c != '%') {
				scan_unget(st, c);
				return assigned;
			}
			f++;
			continue;
		}
		int suppress = 0, width = 0, len = 0;

		if (*f == '*') {
			suppress = 1;
			f++;
		}
		while (*f >= '0' && *f <= '9') {
			width = width * 10 + (*f - '0');
			f++;
		}
		if (*f == 'h') {
			f++;
			if (*f == 'h') { len = -2; f++; } else len = -1;
		} else if (*f == 'l') {
			f++;
			if (*f == 'l') { len = 2; f++; } else len = 1;
		} else if (*f == 'j') {
			len = 4; f++;
		} else if (*f == 'z') {
			len = 3; f++;
		} else if (*f == 't') {
			len = 3; f++;
		} else if (*f == 'L') {
			len = 2; f++;
		}
		char spec = *f++;
		if (!spec)
			return assigned;
		if (spec == 'n') {
			if (!suppress)
				store_int(va_arg(ap, void *), len, (long long)st->pos);
			continue;
		}
		if (spec == 'c') {
			int w = width ? width : 1;
			char *dst = suppress ? 0 : va_arg(ap, char *);

			for (int i = 0; i < w; i++) {
				c = scan_get(st);
				if (c == EOF)
					return assigned ? assigned : EOF;
				if (dst)
					dst[i] = (char)c;
			}
			if (!suppress)
				assigned++;
			continue;
		}
		if (spec == 's' || spec == '[') {
			if (spec == 's')
				scan_skip_ws(st);
			int w = width ? width : INT_MAX;
			char *dst = suppress ? 0 : va_arg(ap, char *);
			int n = 0;

			if (spec == '[') {
				const char *set = f;

				if (*f == '^')
					f++;
				if (*f == ']')
					f++;
				while (*f && *f != ']')
					f++;
				if (*f == ']')
					f++;
				while (n < w) {
					c = scan_get(st);
					if (c == EOF)
						break;
					if (!is_in_set(c, set)) {
						scan_unget(st, c);
						break;
					}
					if (dst)
						dst[n] = (char)c;
					n++;
				}
			} else {
				while (n < w) {
					c = scan_get(st);
					if (c == EOF || isspace(c)) {
						scan_unget(st, c);
						break;
					}
					if (dst)
						dst[n] = (char)c;
					n++;
				}
			}
			if (!n) {
				if (c == EOF && !assigned)
					return EOF;
				return assigned;
			}
			if (dst)
				dst[n] = 0;
			if (!suppress)
				assigned++;
			continue;
		}
		if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'o' ||
		    spec == 'x' || spec == 'X' || spec == 'p') {
			int base = (spec == 'o') ? 8 : (spec == 'x' || spec == 'X' || spec == 'p') ? 16 :
				   (spec == 'i') ? 0 : 10;
			int neg = 0;
			unsigned long long uv = 0;
			int n = scan_int(st, width, base, &neg, &uv);

			if (!n) {
				if (st->pos >= st->len && !assigned)
					return EOF;
				return assigned;
			}
			if (!suppress) {
				if (spec == 'd' || spec == 'i') {
					long long sv = neg ? -(long long)uv : (long long)uv;

					store_int(va_arg(ap, void *), len, sv);
				} else {
					store_uint(va_arg(ap, void *), len, uv);
				}
				assigned++;
			}
			continue;
		}
		if (spec == 'f' || spec == 'F' || spec == 'e' || spec == 'E' ||
		    spec == 'g' || spec == 'G' || spec == 'a' || spec == 'A') {
			scan_skip_ws(st);
			char buf[128];
			size_t n = 0;
			int w = width ? width : 127;

			while ((int)n < w && n < sizeof(buf) - 1) {
				c = scan_get(st);
				if (c == EOF)
					break;
				if (!(isdigit(c) || c == '.' || c == '+' || c == '-' ||
				      c == 'e' || c == 'E' || c == 'x' || c == 'X' ||
				      c == 'p' || c == 'P' || c == 'i' || c == 'I' ||
				      c == 'n' || c == 'N' || c == 'f' || c == 'F' ||
				      c == 'a' || c == 'A' || c == 't' || c == 'T' ||
				      c == 'y' || c == 'Y')) {
					scan_unget(st, c);
					break;
				}
				buf[n++] = (char)c;
			}
			buf[n] = 0;
			char *endp = 0;
			double val = strtod(buf, &endp);

			if (endp == buf) {
				if (!assigned)
					return EOF;
				return assigned;
			}
			if (!suppress) {
				if (len == 2)
					*va_arg(ap, long double *) = (long double)val;
				else if (len == 1)
					*va_arg(ap, double *) = val;
				else
					*va_arg(ap, float *) = (float)val;
				assigned++;
			}
			continue;
		}
		return assigned;
	}
	return assigned;
}

int vsscanf(const char *str, const char *fmt, va_list ap)
{
	struct scan_state st;

	st.s = str ? str : "";
	st.pos = 0;
	st.len = strlen(st.s);
	return vscan_core(&st, fmt, ap);
}

int sscanf(const char *str, const char *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = vsscanf(str, fmt, ap);
	va_end(ap);
	return r;
}

int vfscanf(FILE *stream, const char *fmt, va_list ap)
{
	char *buf = 0;
	size_t cap = 0, len = 0;
	int c;
	int r;

	for (;;) {
		c = fgetc(stream);
		if (c == EOF)
			break;
		if (len + 1 >= cap) {
			size_t ncap = cap ? cap * 2 : 256;
			char *nbuf = realloc(buf, ncap);

			if (!nbuf)
				break;
			buf = nbuf;
			cap = ncap;
		}
		buf[len++] = (char)c;
	}
	if (!buf)
		return EOF;
	if (len + 1 >= cap) {
		char *nbuf = realloc(buf, len + 1);

		if (!nbuf) {
			free(buf);
			return EOF;
		}
		buf = nbuf;
	}
	buf[len] = 0;
	r = vsscanf(buf, fmt, ap);
	free(buf);
	return r;
}

int fscanf(FILE *stream, const char *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = vfscanf(stream, fmt, ap);
	va_end(ap);
	return r;
}

int vscanf(const char *fmt, va_list ap)
{
	return vfscanf(stdin, fmt, ap);
}

int scanf(const char *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = vscanf(fmt, ap);
	va_end(ap);
	return r;
}
