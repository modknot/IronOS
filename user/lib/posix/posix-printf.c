/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include "posix-printf-internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>

void printf_out_c(struct printf_out *o, char c)
{
	if (o->buf && o->len + 1 < o->cap)
		o->buf[o->len] = c;
	if (o->fd >= 0)
		(void)write(o->fd, &c, 1);
	o->len++;
}

void printf_out_repeat(struct printf_out *o, char c, int count)
{
	while (count-- > 0)
		printf_out_c(o, c);
}

enum len_mod {
	LEN_INT,
	LEN_CHAR,
	LEN_SHORT,
	LEN_LONG,
	LEN_LLONG,
	LEN_SIZE,
	LEN_PTRDIFF,
	LEN_INTMAX,
	LEN_LDBL,
};

static long long get_signed(va_list ap, enum len_mod len)
{
	switch (len) {
	case LEN_CHAR: return (signed char)va_arg(ap, int);
	case LEN_SHORT: return (short)va_arg(ap, int);
	case LEN_LONG: return va_arg(ap, long);
	case LEN_LLONG: return va_arg(ap, long long);
	case LEN_SIZE: return (long long)va_arg(ap, ssize_t);
	case LEN_PTRDIFF: return (long long)va_arg(ap, ptrdiff_t);
	case LEN_INTMAX: return (long long)va_arg(ap, intmax_t);
	default: return va_arg(ap, int);
	}
}

static unsigned long long get_unsigned(va_list ap, enum len_mod len)
{
	switch (len) {
	case LEN_CHAR: return (unsigned char)va_arg(ap, unsigned int);
	case LEN_SHORT: return (unsigned short)va_arg(ap, unsigned int);
	case LEN_LONG: return va_arg(ap, unsigned long);
	case LEN_LLONG: return va_arg(ap, unsigned long long);
	case LEN_SIZE: return (unsigned long long)va_arg(ap, size_t);
	case LEN_PTRDIFF: return (unsigned long long)va_arg(ap, ptrdiff_t);
	case LEN_INTMAX: return (unsigned long long)va_arg(ap, uintmax_t);
	default: return va_arg(ap, unsigned int);
	}
}

static void emit_number(struct printf_out *o, int left, int zero, int alt,
			int width, int prec, int has_prec, int base,
			int upper, char sign, unsigned long long value)
{
	char digits[32];
	const char *prefix = "";
	char pbuf[3];
	int plen = 0;
	int dlen = 0;
	int zeros = 0;
	int total;
	int i;

	if (sign) {
		pbuf[plen++] = sign;
	}
	if (alt && base == 16 && value != 0) {
		pbuf[plen++] = '0';
		pbuf[plen++] = upper ? 'X' : 'x';
	}
	pbuf[plen] = '\0';
	prefix = pbuf;

	if (value == 0) {
		if (!(has_prec && prec == 0))
			digits[dlen++] = '0';
	} else {
		const char *tab = upper ? "0123456789ABCDEF" : "0123456789abcdef";

		while (value) {
			digits[dlen++] = tab[value % (unsigned int)base];
			value /= (unsigned int)base;
		}
	}
	if (has_prec) {
		if (prec > dlen)
			zeros = prec - dlen;
	} else if (zero && !left) {
		int need = width - plen - dlen;

		if (need > 0)
			zeros = need;
	}
	if (alt && base == 8 && (dlen == 0 || digits[dlen - 1] != '0')) {
		if (zeros > 0)
			zeros--;
		else
			digits[dlen++] = '0';
	}
	total = plen + zeros + dlen;
	if (!left)
		printf_out_repeat(o, ' ', width - total);
	for (i = 0; i < plen; i++)
		printf_out_c(o, prefix[i]);
	printf_out_repeat(o, '0', zeros);
	for (i = dlen - 1; i >= 0; i--)
		printf_out_c(o, digits[i]);
	if (left)
		printf_out_repeat(o, ' ', width - total);
}

int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	struct printf_out o;
	const char *p = fmt;

	o.buf = size ? buf : 0;
	o.cap = size;
	o.len = 0;
	o.fd = -1;
	if (!fmt) {
		if (buf && size)
			buf[0] = '\0';
		return 0;
	}
	while (*p) {
		int left = 0, plus = 0, space = 0, zero = 0, alt = 0;
		int width = 0, prec = 0, has_prec = 0;
		enum len_mod len = LEN_INT;
		char conv;

		if (*p != '%') {
			printf_out_c(&o, *p++);
			continue;
		}
		p++;
		for (;;) {
			if (*p == '-') left = 1;
			else if (*p == '+') plus = 1;
			else if (*p == ' ') space = 1;
			else if (*p == '0') zero = 1;
			else if (*p == '#') alt = 1;
			else break;
			p++;
		}
		if (*p == '*') {
			width = va_arg(ap, int);
			if (width < 0) {
				left = 1;
				width = -width;
			}
			p++;
		} else {
			while (*p >= '0' && *p <= '9')
				width = width * 10 + (*p++ - '0');
		}
		if (*p == '.') {
			has_prec = 1;
			p++;
			if (*p == '*') {
				prec = va_arg(ap, int);
				if (prec < 0) {
					has_prec = 0;
					prec = 0;
				}
				p++;
			} else {
				while (*p >= '0' && *p <= '9')
					prec = prec * 10 + (*p++ - '0');
			}
		}
		if (*p == 'h') {
			p++;
			if (*p == 'h') {
				len = LEN_CHAR;
				p++;
			} else {
				len = LEN_SHORT;
			}
		} else if (*p == 'l') {
			p++;
			if (*p == 'l') {
				len = LEN_LLONG;
				p++;
			} else {
				len = LEN_LONG;
			}
		} else if (*p == 'z') {
			len = LEN_SIZE;
			p++;
		} else if (*p == 't') {
			len = LEN_PTRDIFF;
			p++;
		} else if (*p == 'j') {
			len = LEN_INTMAX;
			p++;
		} else if (*p == 'L') {
			len = LEN_LDBL;
			p++;
		}
		conv = *p ? *p++ : '\0';
		switch (conv) {
		case 'd':
		case 'i': {
			long long sv = get_signed(ap, len);
			unsigned long long uv;
			char sign = 0;

			if (sv < 0) {
				sign = '-';
				uv = (unsigned long long)(-(sv + 1)) + 1;
			} else {
				if (plus)
					sign = '+';
				else if (space)
					sign = ' ';
				uv = (unsigned long long)sv;
			}
			emit_number(&o, left, zero, alt, width, prec,
				    has_prec, 10, 0, sign, uv);
			break;
		}
		case 'u':
		case 'x':
		case 'X':
		case 'o': {
			int base = conv == 'o' ? 8 : (conv == 'u' ? 10 : 16);

			emit_number(&o, left, zero, alt, width, prec,
				    has_prec, base, conv == 'X', 0,
				    get_unsigned(ap, len));
			break;
		}
		case 'p': {
			uintptr_t v = (uintptr_t)va_arg(ap, void *);

			emit_number(&o, left, zero, 1, width, prec,
				    has_prec, 16, 0, 0, v);
			break;
		}
		case 'f':
		case 'F':
		case 'e':
		case 'E':
		case 'g':
		case 'G':
		case 'a':
		case 'A': {
			double dv;

			if (len == LEN_LDBL)
				dv = (double)va_arg(ap, long double);
			else
				dv = va_arg(ap, double);
			printf_emit_float(&o, dv, conv, left, plus, space, zero,
					  alt, width, prec, has_prec);
			break;
		}
		case 'c': {
			int c = va_arg(ap, int);

			if (!left)
				printf_out_repeat(&o, ' ', width - 1);
			printf_out_c(&o, (char)c);
			if (left)
				printf_out_repeat(&o, ' ', width - 1);
			break;
		}
		case 's': {
			const char *s = va_arg(ap, const char *);
			int n;
			int outn;

			if (!s)
				s = "(null)";
			n = (int)strlen(s);
			if (has_prec && prec < n)
				n = prec;
			outn = n;
			if (!left)
				printf_out_repeat(&o, ' ', width - outn);
			while (n--)
				printf_out_c(&o, *s++);
			if (left)
				printf_out_repeat(&o, ' ', width - outn);
			break;
		}
		case 'n': {
			int *np = va_arg(ap, int *);

			if (np)
				*np = (int)o.len;
			break;
		}
		case '%':
			printf_out_c(&o, '%');
			break;
		default:
			printf_out_c(&o, '%');
			if (conv)
				printf_out_c(&o, conv);
			break;
		}
	}
	if (buf && size)
		buf[o.len < size ? o.len : size - 1] = '\0';
	return (int)o.len;
}

int vsprintf(char *buf, const char *fmt, va_list ap)
{
	return vsnprintf(buf, (size_t)-1, fmt, ap);
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return ret;
}

int sprintf(char *buf, const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = vsprintf(buf, fmt, ap);
	va_end(ap);
	return ret;
}

int vfprintf(FILE *stream, const char *fmt, va_list ap)
{
	char tmp[256];
	va_list copy;
	int need;
	int fd;

	if (!stream)
		return -1;
	va_copy(copy, ap);
	need = vsnprintf(tmp, sizeof(tmp), fmt, copy);
	va_end(copy);
	fd = fileno(stream);
	if (need < (int)sizeof(tmp))
		return need < 0 ? -1 : (write(fd, tmp, (size_t)need) == need ? need : -1);
	{
		char *big = malloc((size_t)need + 1);
		int ret;

		if (!big)
			return -1;
		va_copy(copy, ap);
		vsnprintf(big, (size_t)need + 1, fmt, copy);
		va_end(copy);
		ret = write(fd, big, (size_t)need) == need ? need : -1;
		free(big);
		return ret;
	}
}

int fprintf(FILE *stream, const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = vfprintf(stream, fmt, ap);
	va_end(ap);
	return ret;
}

int vprintf(const char *fmt, va_list ap)
{
	return vfprintf(stdout, fmt, ap);
}

int printf(const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = vfprintf(stdout, fmt, ap);
	va_end(ap);
	return ret;
}

int dprintf(int fd, const char *fmt, ...)
{
	char tmp[256];
	va_list ap, copy;
	int need;

	va_start(ap, fmt);
	va_copy(copy, ap);
	need = vsnprintf(tmp, sizeof(tmp), fmt, copy);
	va_end(copy);
	if (need < (int)sizeof(tmp)) {
		va_end(ap);
		return need < 0 ? -1 : (write(fd, tmp, (size_t)need) == need ? need : -1);
	}
	{
		char *big = malloc((size_t)need + 1);
		int ret;

		if (!big) {
			va_end(ap);
			return -1;
		}
		vsnprintf(big, (size_t)need + 1, fmt, ap);
		va_end(ap);
		ret = write(fd, big, (size_t)need) == need ? need : -1;
		free(big);
		return ret;
	}
}
