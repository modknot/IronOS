/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define FLAG_LEFT  0x01
#define FLAG_ZERO  0x02
#define FLAG_PLUS  0x04
#define FLAG_SPACE 0x08
#define FLAG_HASH  0x10

#define MAX_WIDTH 4096

struct out {
	char *buf;
	size_t size;
	size_t pos;
};

static void emit(struct out *o, char c)
{
	if (o->size && o->pos < o->size - 1)
		o->buf[o->pos] = c;

	o->pos++;
}

static void emit_pad(struct out *o, char c, unsigned int count)
{
	while (count--)
		emit(o, c);
}

static void emit_number(struct out *o, unsigned long long value, unsigned int base,
			unsigned int width, unsigned int flags, char sign,
			char prefix)
{
	char digits[32];
	unsigned int ndigits = 0;
	unsigned int i;
	unsigned int total;

	if (value == 0) {
		digits[ndigits++] = '0';
	} else {
		while (value) {
			unsigned int d = (unsigned int)(value % base);

			digits[ndigits++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
			value /= base;
		}
	}

	total = ndigits;
	if (sign)
		total++;
	if (prefix)
		total += 2;

	if (width > MAX_WIDTH)
		width = MAX_WIDTH;

	if (!(flags & FLAG_LEFT) && !(flags & FLAG_ZERO) && width > total)
		emit_pad(o, ' ', width - total);

	if (sign)
		emit(o, sign);

	if (prefix) {
		emit(o, '0');
		emit(o, prefix);
	}

	if ((flags & FLAG_ZERO) && !(flags & FLAG_LEFT) && width > total)
		emit_pad(o, '0', width - total);

	for (i = 0; i < ndigits; i++)
		emit(o, digits[ndigits - 1 - i]);

	if ((flags & FLAG_LEFT) && width > total)
		emit_pad(o, ' ', width - total);
}

int vsnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	struct out o = { .buf = buf, .size = size, .pos = 0 };

	while (*fmt) {
		char c = *fmt++;

		if (c != '%') {
			emit(&o, c);
			continue;
		}

		if (*fmt == '%') {
			fmt++;
			emit(&o, '%');
			continue;
		}

		unsigned int width = 0;
		unsigned int flags = 0;
		int long_mode = 0;
		int is_long = 0;

		for (;;) {
			if (*fmt == '-')
				flags |= FLAG_LEFT;
			else if (*fmt == '0')
				flags |= FLAG_ZERO;
			else if (*fmt == '+')
				flags |= FLAG_PLUS;
			else if (*fmt == ' ')
				flags |= FLAG_SPACE;
			else if (*fmt == '#')
				flags |= FLAG_HASH;
			else
				break;
			fmt++;
		}

		while (*fmt >= '0' && *fmt <= '9') {
			width = width * 10 + (unsigned int)(*fmt - '0');
			fmt++;
		}

		if (*fmt == 'l') {
			fmt++;
			is_long = 1;
			if (*fmt == 'l') {
				fmt++;
				long_mode = 1;
			}
		} else if (*fmt == 'z' || *fmt == 't') {
			fmt++;
			long_mode = 1;
		} else if (*fmt == 'h') {
			fmt++;
			if (*fmt == 'h')
				fmt++;
		}

		c = *fmt++;
		switch (c) {
		case 'c': {
			char ch = (char)va_arg(args, int);
			unsigned int pad = width > 1 ? width - 1 : 0;

			if (!(flags & FLAG_LEFT))
				emit_pad(&o, ' ', pad);
			emit(&o, ch);
			if (flags & FLAG_LEFT)
				emit_pad(&o, ' ', pad);
			break;
		}
		case 's': {
			const char *s = va_arg(args, const char *);
			size_t len;
			unsigned int pad;

			if (!s)
				s = "(null)";
			len = strlen(s);
			pad = width > len ? width - (unsigned int)len : 0;

			if (!(flags & FLAG_LEFT))
				emit_pad(&o, ' ', pad);
			while (*s)
				emit(&o, *s++);
			if (flags & FLAG_LEFT)
				emit_pad(&o, ' ', pad);
			break;
		}
		case 'd':
		case 'i': {
			long long v = long_mode ? va_arg(args, long long)
						: is_long ? va_arg(args, long long)
						: (long long)va_arg(args, int);
			char sign = 0;
			unsigned long long uv;

			if (v < 0) {
				sign = '-';
				uv = (unsigned long long)(-(v + 1)) + 1;
			} else {
				uv = (unsigned long long)v;
				if (flags & FLAG_PLUS)
					sign = '+';
				else if (flags & FLAG_SPACE)
					sign = ' ';
			}
			emit_number(&o, uv, 10, width, flags, sign, 0);
			break;
		}
		case 'u': {
			unsigned long long v = long_mode ? va_arg(args, unsigned long long)
							 : is_long ? va_arg(args, unsigned long long)
							 : (unsigned long long)va_arg(args, unsigned int);

			emit_number(&o, v, 10, width, flags, 0, 0);
			break;
		}
		case 'o': {
			unsigned long long v = long_mode ? va_arg(args, unsigned long long)
							 : is_long ? va_arg(args, unsigned long long)
							 : (unsigned long long)va_arg(args, unsigned int);

			emit_number(&o, v, 8, width, flags, 0, 0);
			break;
		}
		case 'x':
		case 'X': {
			unsigned long long v = long_mode ? va_arg(args, unsigned long long)
							 : is_long ? va_arg(args, unsigned long long)
							 : (unsigned long long)va_arg(args, unsigned int);
			char prefix = (flags & FLAG_HASH) && v ? 'x' : 0;

			emit_number(&o, v, 16, width, flags, 0, prefix);
			break;
		}
		case 'p': {
			unsigned long long v = (unsigned long long)va_arg(args, void *);

			emit_number(&o, v, 16, width, FLAG_ZERO, 0, 'x');
			break;
		}
		default:
			emit(&o, '%');
			emit(&o, c);
			break;
		}
	}

	if (size)
		buf[o.pos < size ? o.pos : size - 1] = '\0';

	return (int)o.pos;
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list args;
	int len;

	va_start(args, fmt);
	len = vsnprintf(buf, size, fmt, args);
	va_end(args);

	return len;
}
