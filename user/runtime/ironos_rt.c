/* SPDX-License-Identifier: GPL-2.0 */
#include <stdarg.h>

#include "ironos_rt.h"

void *memcpy(void *dst, const void *src, size_t length)
{
	return rt_memcpy(dst, src, length);
}

void *memset(void *dst, int value, size_t length)
{
	return rt_memset(dst, value, length);
}

void *memmove(void *dst, const void *src, size_t length)
{
	unsigned char *d = dst;
	const unsigned char *s = src;

	if (d < s) {
		while (length--)
			*d++ = *s++;
	} else if (d > s) {
		d += length;
		s += length;
		while (length--)
			*--d = *--s;
	}
	return dst;
}

int memcmp(const void *left, const void *right, size_t length)
{
	const unsigned char *a = left;
	const unsigned char *b = right;

	while (length--) {
		if (*a != *b)
			return (int)*a - (int)*b;
		a++;
		b++;
	}
	return 0;
}

size_t strlen(const char *text)
{
	return rt_strlen(text);
}

int strcmp(const char *left, const char *right)
{
	return rt_strcmp(left, right);
}

int strncmp(const char *left, const char *right, size_t length)
{
	return rt_strncmp(left, right, length);
}

char *strcpy(char *dst, const char *src)
{
	return rt_strcpy(dst, src);
}

char *strncpy(char *dst, const char *src, size_t length)
{
	return rt_strncpy(dst, src, length);
}

void rt_write(const char *buffer, size_t length)
{
	size_t done = 0;

	while (done < length) {
		long n = ironos_write(buffer + done, length - done);

		if (n <= 0)
			break;
		done += (size_t)n;
	}
}

void rt_putc(char c)
{
	rt_write(&c, 1);
}

void rt_puts(const char *text)
{
	if (text)
		rt_write(text, rt_strlen(text));
}

size_t rt_strlen(const char *text)
{
	size_t length = 0;

	while (text && text[length])
		length++;
	return length;
}

int rt_strcmp(const char *left, const char *right)
{
	while (*left && *left == *right) {
		left++;
		right++;
	}
	return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

int rt_strncmp(const char *left, const char *right, size_t length)
{
	while (length && *left && *left == *right) {
		left++;
		right++;
		length--;
	}
	if (!length)
		return 0;
	return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

char *rt_strcpy(char *dst, const char *src)
{
	char *out = dst;

	while ((*dst++ = *src++) != '\0')
		;
	return out;
}

char *rt_strncpy(char *dst, const char *src, size_t length)
{
	size_t i = 0;

	while (i < length && src[i]) {
		dst[i] = src[i];
		i++;
	}
	while (i < length)
		dst[i++] = '\0';
	return dst;
}

void *rt_memcpy(void *dst, const void *src, size_t length)
{
	unsigned char *d = dst;
	const unsigned char *s = src;

	while (length--)
		*d++ = *s++;
	return dst;
}

void *rt_memset(void *dst, int value, size_t length)
{
	unsigned char *d = dst;

	while (length--)
		*d++ = (unsigned char)value;
	return dst;
}

int rt_atoi(const char *text)
{
	int sign = 1;
	int value = 0;

	while (*text == ' ' || *text == '\t')
		text++;
	if (*text == '-') {
		sign = -1;
		text++;
	} else if (*text == '+') {
		text++;
	}
	while (*text >= '0' && *text <= '9') {
		value = value * 10 + (*text - '0');
		text++;
	}
	return value * sign;
}

static void rt_put_number(unsigned long value, int negative, int width,
			  char pad)
{
	char digits[24];
	int count = 0;

	if (!value)
		digits[count++] = '0';
	while (value) {
		digits[count++] = (char)('0' + value % 10);
		value /= 10;
	}
	if (negative)
		width--;
	while (width > count) {
		rt_putc(pad);
		width--;
	}
	if (negative)
		rt_putc('-');
	while (count--)
		rt_putc(digits[count]);
}

static void rt_put_hex(unsigned long value, int uppercase)
{
	static const char lower[] = "0123456789abcdef";
	static const char upper[] = "0123456789ABCDEF";
	const char *digits = uppercase ? upper : lower;
	char out[16];
	int count = 0;

	if (!value)
		out[count++] = '0';
	while (value) {
		out[count++] = digits[value & 0xf];
		value >>= 4;
	}
	while (count--)
		rt_putc(out[count]);
}

void rt_printf(const char *format, ...)
{
	va_list args;

	va_start(args, format);
	while (*format) {
		int width = 0;
		char pad = ' ';
		int is_long = 0;

		if (*format != '%') {
			rt_putc(*format++);
			continue;
		}
		format++;
		if (*format == '0') {
			pad = '0';
			format++;
		}
		while (*format >= '0' && *format <= '9') {
			width = width * 10 + (*format - '0');
			format++;
		}
		if (*format == 'l') {
			is_long = 1;
			format++;
		}
		switch (*format) {
		case 's': {
			const char *text = va_arg(args, const char *);

			rt_puts(text ? text : "(null)");
			break;
		}
		case 'c':
			rt_putc((char)va_arg(args, int));
			break;
		case 'd': {
			long value = is_long ? va_arg(args, long) :
				     (long)va_arg(args, int);

			rt_put_number((unsigned long)(value < 0 ? -value : value),
				      value < 0, width, pad);
			break;
		}
		case 'u': {
			unsigned long value = is_long ?
					      va_arg(args, unsigned long) :
					      va_arg(args, unsigned int);

			rt_put_number(value, 0, width, pad);
			break;
		}
		case 'x':
		case 'X': {
			unsigned long value = is_long ?
					      va_arg(args, unsigned long) :
					      va_arg(args, unsigned int);

			rt_put_hex(value, *format == 'X');
			break;
		}
		case '%':
			rt_putc('%');
			break;
		case '\0':
			format--;
			break;
		default:
			rt_putc('%');
			rt_putc(*format);
			break;
		}
		format++;
	}
	va_end(args);
}

long rt_getline(char *buffer, size_t size)
{
	long count;
	size_t length;

	if (size < 2)
		return -1;
	count = ironos_console_read(buffer, size - 1);
	if (count <= 0)
		return count;
	length = (size_t)count;
	buffer[length] = '\0';
	while (length && (buffer[length - 1] == '\n' ||
			  buffer[length - 1] == '\r'))
		buffer[--length] = '\0';
	return (long)length;
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	int argc = start ? (int)start->argc : 0;
	char **argv = start ? start->argv : 0;

	ironos_program_base = start ? start->base : 0;
	ironos_exit_code(ironos_main(argc, argv));
}