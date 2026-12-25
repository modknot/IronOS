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

static long wcstol_impl(const wchar_t *s, wchar_t **end, int base, int is_unsigned,
			int is_longlong, unsigned long long *uv, long long *sv)
{
	const wchar_t *p = s;
	int neg = 0, any = 0;
	unsigned long long acc = 0;
	unsigned long long limit;
	int overflow = 0;

	while (iswspace(*p))
		p++;
	if (*p == '-' || *p == '+') {
		neg = *p == '-';
		p++;
	}
	if ((base == 0 || base == 16) && *p == '0' &&
	    (p[1] == 'x' || p[1] == 'X')) {
		base = 16;
		p += 2;
	} else if (base == 0) {
		base = *p == '0' ? 8 : 10;
	}
	if (base < 2 || base > 36) {
		errno = EINVAL;
		if (end)
			*end = (wchar_t *)s;
		return 0;
	}
	limit = is_unsigned ? ULLONG_MAX :
		(neg ? (unsigned long long)LLONG_MAX + 1ULL : (unsigned long long)LLONG_MAX);
	for (;; p++) {
		int d;

		if (*p >= '0' && *p <= '9')
			d = *p - '0';
		else if (*p >= 'a' && *p <= 'z')
			d = *p - 'a' + 10;
		else if (*p >= 'A' && *p <= 'Z')
			d = *p - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		any = 1;
		if (acc > (limit - (unsigned)d) / (unsigned)base)
			overflow = 1;
		else
			acc = acc * (unsigned)base + (unsigned)d;
	}
	if (end)
		*end = (wchar_t *)(any ? p : s);
	if (overflow) {
		errno = ERANGE;
		acc = limit;
	}
	if (is_unsigned) {
		*uv = acc;
	} else if (neg) {
		if (acc > (unsigned long long)LLONG_MAX + 1ULL)
			acc = (unsigned long long)LLONG_MAX + 1ULL;
		*sv = acc == (unsigned long long)LLONG_MAX + 1ULL ? LLONG_MIN : -(long long)acc;
	} else {
		if (acc > (unsigned long long)LLONG_MAX)
			acc = (unsigned long long)LLONG_MAX;
		*sv = (long long)acc;
	}
	(void)is_longlong;
	return 0;
}

long wcstol(const wchar_t *s, wchar_t **end, int base)
{
	long long v = 0;

	wcstol_impl(s, end, base, 0, 0, 0, &v);
	if (v > LONG_MAX) { errno = ERANGE; return LONG_MAX; }
	if (v < LONG_MIN) { errno = ERANGE; return LONG_MIN; }
	return (long)v;
}

long long wcstoll(const wchar_t *s, wchar_t **end, int base)
{
	long long v = 0;

	wcstol_impl(s, end, base, 0, 1, 0, &v);
	return v;
}

unsigned long wcstoul(const wchar_t *s, wchar_t **end, int base)
{
	unsigned long long v = 0;

	wcstol_impl(s, end, base, 1, 0, &v, 0);
	if (v > ULONG_MAX) { errno = ERANGE; return ULONG_MAX; }
	return (unsigned long)v;
}

unsigned long long wcstoull(const wchar_t *s, wchar_t **end, int base)
{
	unsigned long long v = 0;

	wcstol_impl(s, end, base, 1, 1, &v, 0);
	return v;
}

double wcstod(const wchar_t *s, wchar_t **end)
{
	char buf[128];
	size_t i = 0;
	char *cend;
	double v;

	while (i < sizeof(buf) - 1 && s[i]) {
		buf[i] = (char)s[i];
		i++;
	}
	buf[i] = 0;
	v = strtod(buf, &cend);
	if (end)
		*end = (wchar_t *)(s + (cend - buf));
	return v;
}

float wcstof(const wchar_t *s, wchar_t **end)
{
	return (float)wcstod(s, end);
}

long double wcstold(const wchar_t *s, wchar_t **end)
{
	return (long double)wcstod(s, end);
}

wint_t btowc(int c)
{
	return (c == EOF || c < 0 || c > 127) ? WEOF : (wint_t)c;
}

int wctob(wint_t c)
{
	return c < 128 ? (int)c : EOF;
}

int mbsinit(const mbstate_t *ps)
{
	return !ps || ps->__count == 0;
}

static int utf8_decode(const unsigned char *s, size_t n, wchar_t *out,
		       size_t *used)
{
	unsigned int cp;
	int need;

	if (!n)
		return -2;
	if (s[0] < 0x80) {
		*out = s[0];
		*used = 1;
		return 0;
	}
	if ((s[0] & 0xe0) == 0xc0) {
		cp = s[0] & 0x1f;
		need = 1;
		if (cp < 2)
			return -1;
	} else if ((s[0] & 0xf0) == 0xe0) {
		cp = s[0] & 0x0f;
		need = 2;
	} else if ((s[0] & 0xf8) == 0xf0) {
		cp = s[0] & 0x07;
		need = 3;
	} else {
		return -1;
	}
	if (n < (size_t)need + 1)
		return -2;
	for (int i = 1; i <= need; i++) {
		if ((s[i] & 0xc0) != 0x80)
			return -1;
		cp = (cp << 6) | (s[i] & 0x3f);
	}
	if ((need == 2 && cp < 0x800) || (need == 3 && cp < 0x10000) ||
	    cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
		return -1;
	*out = (wchar_t)cp;
	*used = (size_t)need + 1;
	return 0;
}

static size_t utf8_encode(unsigned int cp, char out[4])
{
	if (cp < 0x80) {
		out[0] = (char)cp;
		return 1;
	}
	if (cp < 0x800) {
		out[0] = (char)(0xc0 | (cp >> 6));
		out[1] = (char)(0x80 | (cp & 0x3f));
		return 2;
	}
	if (cp < 0x10000) {
		out[0] = (char)(0xe0 | (cp >> 12));
		out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
		out[2] = (char)(0x80 | (cp & 0x3f));
		return 3;
	}
	out[0] = (char)(0xf0 | (cp >> 18));
	out[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
	out[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
	out[3] = (char)(0x80 | (cp & 0x3f));
	return 4;
}

size_t mbrtowc(wchar_t *pwc, const char *s, size_t n, mbstate_t *ps)
{
	wchar_t wc;
	size_t used = 0;
	int r;

	if (ps)
		ps->__count = 0;
	if (!s)
		return 0;
	r = utf8_decode((const unsigned char *)s, n, &wc, &used);
	if (r < 0) {
		if (r == -2)
			return (size_t)-2;
		errno = EILSEQ;
		return (size_t)-1;
	}
	if (pwc)
		*pwc = wc;
	return wc == 0 ? 0 : used;
}

size_t wcrtomb(char *s, wchar_t wc, mbstate_t *ps)
{
	char tmp[4];
	size_t n;

	if (ps)
		ps->__count = 0;
	if (!s)
		return 1;
	if ((unsigned int)wc > 0x10ffff) {
		errno = EILSEQ;
		return (size_t)-1;
	}
	n = utf8_encode((unsigned int)wc, tmp);
	memcpy(s, tmp, n);
	return n;
}

size_t mbrlen(const char *s, size_t n, mbstate_t *ps)
{
	return mbrtowc(0, s, n, ps);
}

size_t mbsrtowcs(wchar_t *dst, const char **src, size_t len, mbstate_t *ps)
{
	const char *s = *src;
	size_t count = 0;

	(void)ps;
	for (;;) {
		wchar_t wc;
		size_t used = 0;
		int r = utf8_decode((const unsigned char *)s, strlen(s) + 1, &wc,
				    &used);

		if (r < 0) {
			errno = EILSEQ;
			*src = s;
			return (size_t)-1;
		}
		if (wc == 0) {
			if (dst)
				dst[count] = 0;
			*src = dst ? 0 : s;
			return count;
		}
		if (dst) {
			if (count >= len)
				break;
			dst[count] = wc;
		}
		s += used;
		count++;
	}
	*src = s;
	return count;
}

size_t wcsrtombs(char *dst, const wchar_t **src, size_t len, mbstate_t *ps)
{
	const wchar_t *s = *src;
	size_t total = 0;

	(void)ps;
	for (;;) {
		char tmp[4];
		size_t n;

		if (*s == 0) {
			if (dst) {
				if (len == 0)
					break;
				*dst = 0;
			}
			*src = dst ? 0 : s;
			return total;
		}
		n = utf8_encode((unsigned int)*s, tmp);
		if (dst && len < n)
			break;
		if (dst) {
			memcpy(dst, tmp, n);
			dst += n;
			len -= n;
		}
		s++;
		total += n;
	}
	*src = s;
	return total;
}

size_t mbsnrtowcs(wchar_t *dst, const char **src, size_t nms, size_t len,
		  mbstate_t *ps)
{
	const char *s = *src;
	const char *end = s + nms;
	size_t count = 0;

	(void)ps;
	for (;;) {
		wchar_t wc;
		size_t used = 0;
		int r;

		if (s >= end) {
			*src = s;
			return count;
		}
		r = utf8_decode((const unsigned char *)s, (size_t)(end - s), &wc,
				&used);
		if (r < 0) {
			if (r == -2)
				return (size_t)-2;
			errno = EILSEQ;
			return (size_t)-1;
		}
		if (wc == 0) {
			if (dst)
				dst[count] = 0;
			*src = dst ? 0 : s;
			return count;
		}
		if (dst) {
			if (count >= len)
				break;
			dst[count] = wc;
		}
		s += used;
		count++;
	}
	*src = s;
	return count;
}

size_t wcsnrtombs(char *dst, const wchar_t **src, size_t nwc, size_t len,
		  mbstate_t *ps)
{
	const wchar_t *s = *src;
	size_t total = 0;

	(void)ps;
	for (size_t wi = 0; wi < nwc; wi++, s++) {
		char tmp[4];
		size_t n;

		if (*s == 0) {
			if (dst) {
				if (len == 0)
					break;
				*dst = 0;
			}
			*src = dst ? 0 : s;
			return total;
		}
		n = utf8_encode((unsigned int)*s, tmp);
		if (dst && len < n)
			break;
		if (dst) {
			memcpy(dst, tmp, n);
			dst += n;
			len -= n;
		}
		total += n;
	}
	*src = s;
	return total;
}

size_t wcsftime(wchar_t *s, size_t max, const wchar_t *fmt,
		const struct tm *tm)
{
	char cf[256], out[512];
	size_t i = 0;

	while (i < sizeof(cf) - 1 && fmt[i]) {
		cf[i] = (char)fmt[i];
		i++;
	}
	cf[i] = 0;
	if (!strftime(out, sizeof(out), cf, tm))
		return 0;
	for (i = 0; i < max - 1 && out[i]; i++)
		s[i] = (wchar_t)(unsigned char)out[i];
	if (max)
		s[i] = 0;
	return i;
}

int fwide(FILE *stream, int mode)
{
	(void)stream;
	return mode ? mode : 0;
}

wint_t fputwc(wchar_t c, FILE *stream)
{
	char tmp[4];
	size_t n = utf8_encode((unsigned int)c, tmp);

	if (fwrite(tmp, 1, n, stream) != n)
		return WEOF;
	return (wint_t)c;
}

wint_t putwc(wchar_t c, FILE *stream)
{
	return fputwc(c, stream);
}

wint_t putwchar(wchar_t c)
{
	return fputwc(c, stdout);
}

wint_t fgetwc(FILE *stream)
{
	int c = fgetc(stream);

	if (c == EOF)
		return WEOF;
	if (c < 0x80)
		return (wint_t)c;
	{
		char seq[4];
		size_t need = (c & 0xe0) == 0xc0 ? 1 :
			      (c & 0xf0) == 0xe0 ? 2 :
			      (c & 0xf8) == 0xf0 ? 3 : 0;
		wchar_t wc;
		size_t used;

		if (!need)
			return WEOF;
		seq[0] = (char)c;
		for (size_t i = 0; i < need; i++) {
			int d = fgetc(stream);

			if (d == EOF)
				return WEOF;
			seq[i + 1] = (char)d;
		}
		if (utf8_decode((const unsigned char *)seq, need + 1, &wc, &used) < 0)
			return WEOF;
		return (wint_t)wc;
	}
}

wint_t getwc(FILE *stream)
{
	return fgetwc(stream);
}

wint_t getwchar(void)
{
	return fgetwc(stdin);
}

wint_t ungetwc(wint_t c, FILE *stream)
{
	if (c == WEOF)
		return WEOF;
	if (c < 128)
		return ungetc((int)c, stream);
	return WEOF;
}

wchar_t *fgetws(wchar_t *s, int n, FILE *stream)
{
	int i = 0;

	if (!s || n <= 0)
		return 0;
	while (i < n - 1) {
		wint_t c = fgetwc(stream);

		if (c == WEOF) {
			if (!i)
				return 0;
			break;
		}
		s[i++] = (wchar_t)c;
		if (c == '\n')
			break;
	}
	s[i] = 0;
	return s;
}

int fputws(const wchar_t *s, FILE *stream)
{
	while (*s) {
		if (fputwc(*s++, stream) == WEOF)
			return -1;
	}
	return 0;
}

static int wide_vfprintf(FILE *stream, const wchar_t *fmt, va_list ap)
{
	char cf[1024], out[4096];
	size_t i = 0;
	int n;

	while (i < sizeof(cf) - 1 && fmt[i]) {
		cf[i] = (char)fmt[i];
		i++;
	}
	cf[i] = 0;
	n = vsnprintf(out, sizeof(out), cf, ap);
	if (n < 0)
		return n;
	if (stream) {
		for (int j = 0; j < n && j < (int)sizeof(out) - 1; j++)
			if (fputwc((wchar_t)(unsigned char)out[j], stream) == WEOF)
				return -1;
	}
	return n;
}

int fwprintf(FILE *stream, const wchar_t *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = wide_vfprintf(stream, fmt, ap);
	va_end(ap);
	return r;
}

int vfwprintf(FILE *stream, const wchar_t *fmt, va_list ap)
{
	return wide_vfprintf(stream, fmt, ap);
}

int wprintf(const wchar_t *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = wide_vfprintf(stdout, fmt, ap);
	va_end(ap);
	return r;
}

int vwprintf(const wchar_t *fmt, va_list ap)
{
	return wide_vfprintf(stdout, fmt, ap);
}

int vswprintf(wchar_t *s, size_t n, const wchar_t *fmt, va_list ap)
{
	char cf[1024], out[4096];
	size_t i = 0;
	int r;

	while (i < sizeof(cf) - 1 && fmt[i]) {
		cf[i] = (char)fmt[i];
		i++;
	}
	cf[i] = 0;
	r = vsnprintf(out, sizeof(out), cf, ap);
	if (r < 0)
		return r;
	if ((size_t)r >= n) {
		if (n)
			s[0] = 0;
		return -1;
	}
	for (i = 0; i < (size_t)r; i++)
		s[i] = (wchar_t)(unsigned char)out[i];
	s[r] = 0;
	return r;
}

int swprintf(wchar_t *s, size_t n, const wchar_t *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = vswprintf(s, n, fmt, ap);
	va_end(ap);
	return r;
}

int wscanf(const wchar_t *fmt, ...) { (void)fmt; return -1; }
int fwscanf(FILE *stream, const wchar_t *fmt, ...) { (void)stream; (void)fmt; return -1; }
int swscanf(const wchar_t *s, const wchar_t *fmt, ...) { (void)s; (void)fmt; return -1; }

/* uchar.h */
size_t mbrtoc32(char32_t *pc32, const char *s, size_t n, mbstate_t *ps)
{
	wchar_t wc;
	size_t r = mbrtowc(&wc, s, n, ps);

	if (pc32 && r != (size_t)-1 && r != (size_t)-2)
		*pc32 = (char32_t)(unsigned int)wc;
	return r;
}

size_t c32rtomb(char *s, char32_t c32, mbstate_t *ps)
{
	return wcrtomb(s, (wchar_t)c32, ps);
}

size_t mbrtoc16(char16_t *pc16, const char *s, size_t n, mbstate_t *ps)
{
	wchar_t wc;
	size_t r = mbrtowc(&wc, s, n, ps);

	if (r == (size_t)-1 || r == (size_t)-2)
		return r;
	if ((unsigned int)wc > 0xffff) {
		if (pc16)
			*pc16 = (char16_t)0xd800;
		return r;
	}
	if (pc16)
		*pc16 = (char16_t)(unsigned int)wc;
	return r;
}

size_t c16rtomb(char *s, char16_t c16, mbstate_t *ps)
{
	return wcrtomb(s, (wchar_t)c16, ps);
}

/* wctype.h */
static int ascii_wc(wint_t wc)
{
	return wc < 128 ? (int)wc : -1;
}

#define WC_FN(name, fn) int name(wint_t wc) { int c = ascii_wc(wc); return c < 0 ? 0 : fn(c); }
WC_FN(iswalnum, isalnum)
WC_FN(iswalpha, isalpha)
WC_FN(iswblank, isblank)
WC_FN(iswcntrl, iscntrl)
WC_FN(iswdigit, isdigit)
WC_FN(iswgraph, isgraph)
WC_FN(iswlower, islower)
WC_FN(iswprint, isprint)
WC_FN(iswpunct, ispunct)
WC_FN(iswspace, isspace)
WC_FN(iswupper, isupper)
WC_FN(iswxdigit, isxdigit)

int iswascii(wint_t wc)
{
	return wc < 128;
}

wctype_t wctype(const char *name)
{
	static const char *names[] = {
		"alnum", "alpha", "blank", "cntrl", "digit", "graph",
		"lower", "print", "punct", "space", "upper", "xdigit", 0
	};

	if (!name)
		return 0;
	for (int i = 0; names[i]; i++)
		if (strcmp(name, names[i]) == 0)
			return (wctype_t)(i + 1);
	return 0;
}

int iswctype(wint_t wc, wctype_t desc)
{
	switch (desc) {
	case 1: return iswalnum(wc);
	case 2: return iswalpha(wc);
	case 3: return iswblank(wc);
	case 4: return iswcntrl(wc);
	case 5: return iswdigit(wc);
	case 6: return iswgraph(wc);
	case 7: return iswlower(wc);
	case 8: return iswprint(wc);
	case 9: return iswpunct(wc);
	case 10: return iswspace(wc);
	case 11: return iswupper(wc);
	case 12: return iswxdigit(wc);
	default: return 0;
	}
}

static const int tolower_tag = 1;
static const int toupper_tag = 2;

wint_t towlower(wint_t wc)
{
	int c = ascii_wc(wc);

	return c < 0 ? wc : (wint_t)tolower(c);
}

wint_t towupper(wint_t wc)
{
	int c = ascii_wc(wc);

	return c < 0 ? wc : (wint_t)toupper(c);
}

wctrans_t wctrans(const char *name)
{
	if (!name)
		return 0;
	if (strcmp(name, "tolower") == 0)
		return &tolower_tag;
	if (strcmp(name, "toupper") == 0)
		return &toupper_tag;
	return 0;
}

wint_t towctrans(wint_t wc, wctrans_t desc)
{
	if (desc == &tolower_tag)
		return towlower(wc);
	if (desc == &toupper_tag)
		return towupper(wc);
	return wc;
}

int mbtowc(wchar_t *pwc, const char *s, size_t n)
{
	wchar_t wc;
	size_t used = 0;
	int r;

	if (!s)
		return 0;
	r = utf8_decode((const unsigned char *)s, n, &wc, &used);
	if (r < 0)
		return -1;
	if (pwc)
		*pwc = wc;
	return (int)used;
}

int wctomb(char *s, wchar_t wc)
{
	if (!s)
		return 0;
	if ((unsigned int)wc > 0x10ffff)
		return -1;
	return (int)utf8_encode((unsigned int)wc, s);
}

int mblen(const char *s, size_t n)
{
	return mbtowc(0, s, n);
}

#define WCTYPE_L(name) int name##_l(wint_t wc, locale_t loc) { (void)loc; return name(wc); }
WCTYPE_L(iswalnum)
WCTYPE_L(iswalpha)
WCTYPE_L(iswblank)
WCTYPE_L(iswcntrl)
WCTYPE_L(iswdigit)
WCTYPE_L(iswgraph)
WCTYPE_L(iswlower)
WCTYPE_L(iswprint)
WCTYPE_L(iswpunct)
WCTYPE_L(iswspace)
WCTYPE_L(iswupper)
WCTYPE_L(iswxdigit)

wint_t towlower_l(wint_t wc, locale_t loc)
{
	(void)loc;
	return towlower(wc);
}

wint_t towupper_l(wint_t wc, locale_t loc)
{
	(void)loc;
	return towupper(wc);
}
