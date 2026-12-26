/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uchar.h>
#include <wchar.h>
#include <wctype.h>

wchar_t *wcscpy(wchar_t *dst, const wchar_t *src)
{
	wchar_t *r = dst;

	while ((*dst++ = *src++))
		;
	return r;
}

wchar_t *wcsncpy(wchar_t *dst, const wchar_t *src, size_t n)
{
	size_t i = 0;

	for (; i < n && src[i]; i++)
		dst[i] = src[i];
	for (; i < n; i++)
		dst[i] = 0;
	return dst;
}

wchar_t *wcpcpy(wchar_t *dst, const wchar_t *src)
{
	while ((*dst = *src++))
		dst++;
	return dst;
}

wchar_t *wcpncpy(wchar_t *dst, const wchar_t *src, size_t n)
{
	size_t i = 0;

	for (; i < n && src[i]; i++)
		dst[i] = src[i];
	for (; i < n; i++)
		dst[i] = 0;
	return dst + (i < n ? i : n);
}

wchar_t *wcscat(wchar_t *dst, const wchar_t *src)
{
	wcscpy(dst + wcslen(dst), src);
	return dst;
}

wchar_t *wcsncat(wchar_t *dst, const wchar_t *src, size_t n)
{
	wchar_t *p = dst + wcslen(dst);

	while (n-- && *src)
		*p++ = *src++;
	*p = 0;
	return dst;
}

int wcscmp(const wchar_t *a, const wchar_t *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return (*a > *b) - (*a < *b);
}

int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	while (n && *a && *a == *b) {
		a++;
		b++;
		n--;
	}
	if (!n)
		return 0;
	return (*a > *b) - (*a < *b);
}

int wcscasecmp(const wchar_t *a, const wchar_t *b)
{
	while (*a && towlower(*a) == towlower(*b)) {
		a++;
		b++;
	}
	return (int)towlower(*a) - (int)towlower(*b);
}

int wcsncasecmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	while (n && *a && towlower(*a) == towlower(*b)) {
		a++;
		b++;
		n--;
	}
	if (!n)
		return 0;
	return (int)towlower(*a) - (int)towlower(*b);
}

size_t wcslen(const wchar_t *s)
{
	const wchar_t *p = s;

	while (*p)
		p++;
	return (size_t)(p - s);
}

size_t wcsnlen(const wchar_t *s, size_t maxlen)
{
	size_t n = 0;

	while (n < maxlen && s[n])
		n++;
	return n;
}

wchar_t *wcschr(const wchar_t *s, wchar_t c)
{
	for (; *s; s++)
		if (*s == c)
			return (wchar_t *)s;
	return c == 0 ? (wchar_t *)s : 0;
}

wchar_t *wcsrchr(const wchar_t *s, wchar_t c)
{
	const wchar_t *last = 0;

	for (;; s++) {
		if (*s == c)
			last = s;
		if (!*s)
			break;
	}
	return (wchar_t *)last;
}

wchar_t *wcsstr(const wchar_t *hay, const wchar_t *needle)
{
	if (!*needle)
		return (wchar_t *)hay;
	for (; *hay; hay++) {
		const wchar_t *h = hay, *n = needle;

		while (*h && *n && *h == *n) {
			h++;
			n++;
		}
		if (!*n)
			return (wchar_t *)hay;
	}
	return 0;
}

wchar_t *wcspbrk(const wchar_t *s, const wchar_t *accept)
{
	for (; *s; s++) {
		const wchar_t *a;

		for (a = accept; *a; a++)
			if (*s == *a)
				return (wchar_t *)s;
	}
	return 0;
}

size_t wcsspn(const wchar_t *s, const wchar_t *accept)
{
	size_t n = 0;

	while (s[n] && wcschr(accept, s[n]))
		n++;
	return n;
}

size_t wcscspn(const wchar_t *s, const wchar_t *reject)
{
	size_t n = 0;

	while (s[n] && !wcschr(reject, s[n]))
		n++;
	return n;
}

wchar_t *wcstok(wchar_t *s, const wchar_t *delim, wchar_t **save)
{
	wchar_t *p = s ? s : (save ? *save : 0);

	if (!p)
		return 0;
	p += wcsspn(p, delim);
	if (!*p) {
		if (save)
			*save = p;
		return 0;
	}
	{
		wchar_t *end = p + wcscspn(p, delim);

		if (*end) {
			*end = 0;
			end++;
		}
		if (save)
			*save = end;
	}
	return p;
}

wchar_t *wcsdup(const wchar_t *s)
{
	size_t n = wcslen(s) + 1;
	wchar_t *r = malloc(n * sizeof(wchar_t));

	if (r)
		memcpy(r, s, n * sizeof(wchar_t));
	return r;
}

int wcscoll(const wchar_t *a, const wchar_t *b)
{
	return wcscmp(a, b);
}

int wcscoll_l(const wchar_t *a, const wchar_t *b, locale_t loc)
{
	(void)loc;
	return wcscmp(a, b);
}

size_t wcsxfrm_l(wchar_t *dst, const wchar_t *src, size_t n, locale_t loc)
{
	(void)loc;
	return wcsxfrm(dst, src, n);
}

size_t wcsxfrm(wchar_t *dst, const wchar_t *src, size_t n)
{
	size_t len = wcslen(src);

	if (n) {
		size_t copy = len < n - 1 ? len : n - 1;

		memcpy(dst, src, copy * sizeof(wchar_t));
		dst[copy] = 0;
	}
	return len;
}

wchar_t *wmemcpy(wchar_t *dst, const wchar_t *src, size_t n)
{
	return memcpy(dst, src, n * sizeof(wchar_t));
}

wchar_t *wmemmove(wchar_t *dst, const wchar_t *src, size_t n)
{
	return memmove(dst, src, n * sizeof(wchar_t));
}

wchar_t *wmemset(wchar_t *dst, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; i++)
		dst[i] = c;
	return dst;
}

int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (a[i] != b[i])
			return (a[i] > b[i]) - (a[i] < b[i]);
	}
	return 0;
}

wchar_t *wmemchr(const wchar_t *s, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (s[i] == c)
			return (wchar_t *)(s + i);
	return 0;
}
