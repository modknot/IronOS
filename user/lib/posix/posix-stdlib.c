/* SPDX-License-Identifier: GPL-2.0 */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

int abs(int value)
{
	return value < 0 ? -value : value;
}

long labs(long value)
{
	return value < 0 ? -value : value;
}

long long llabs(long long value)
{
	return value < 0 ? -value : value;
}

div_t div(int num, int den)
{
	div_t out = { num / den, num % den };

	return out;
}

ldiv_t ldiv(long num, long den)
{
	ldiv_t out = { num / den, num % den };

	return out;
}

lldiv_t lldiv(long long num, long long den)
{
	lldiv_t out = { num / den, num % den };

	return out;
}

static int digit_value(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 10;
	return -1;
}

static unsigned long long parse_unsigned(const char *text, char **end, int base,
					 int *negative, int *overflow)
{
	const char *p = text;
	unsigned long long value = 0;
	unsigned long long cutoff;
	int any = 0;
	int d;
	int cutlim = 0;

	*negative = 0;
	*overflow = 0;
	cutoff = ULLONG_MAX;
	while (isspace((unsigned char)*p))
		p++;
	if (*p == '+' || *p == '-') {
		*negative = *p == '-';
		p++;
	}
	if ((base == 0 || base == 16) && p[0] == '0' &&
	    (p[1] == 'x' || p[1] == 'X') && digit_value(p[2]) >= 0 &&
	    digit_value(p[2]) < 16) {
		p += 2;
		base = 16;
	} else if (base == 0) {
		base = p[0] == '0' ? 8 : 10;
	}
	if (base < 2 || base > 36) {
		if (end)
			*end = (char *)text;
		errno = EINVAL;
		return 0;
	}
	while ((d = digit_value((unsigned char)*p)) >= 0 && d < base) {
		any = 1;
		if (value > (ULLONG_MAX - (unsigned long long)d) /
				    (unsigned long long)base) {
			*overflow = 1;
			value = ULLONG_MAX;
		} else {
			value = value * (unsigned long long)base +
				(unsigned long long)d;
		}
		p++;
	}
	if (end)
		*end = (char *)(any ? p : text);
	if (*overflow)
		errno = ERANGE;
	(void)cutoff;
	(void)cutlim;
	return value;
}

long strtol(const char *text, char **end, int base)
{
	int negative, overflow;
	unsigned long long magnitude;
	unsigned long long limit;
	const char *p;

	magnitude = parse_unsigned(text, end, base, &negative, &overflow);
	p = end && *end ? *end : text;
	if ((end && *end == text) || (base != 0 && (base < 2 || base > 36)))
		return 0;
	limit = negative ? (unsigned long long)LONG_MAX + 1ULL :
				   (unsigned long long)LONG_MAX;
	if (magnitude > limit) {
		errno = ERANGE;
		return negative ? LONG_MIN : LONG_MAX;
	}
	if (overflow) {
		errno = ERANGE;
		return negative ? LONG_MIN : LONG_MAX;
	}
	return negative ? -(long)magnitude : (long)magnitude;
}

unsigned long strtoul(const char *text, char **end, int base)
{
	int negative, overflow;
	unsigned long long magnitude = parse_unsigned(text, end, base,
						      &negative, &overflow);

	if (magnitude > ULONG_MAX) {
		errno = ERANGE;
		return ULONG_MAX;
	}
	return negative ? 0UL - (unsigned long)magnitude :
				  (unsigned long)magnitude;
}

long long strtoll(const char *text, char **end, int base)
{
	int negative, overflow;
	unsigned long long magnitude = parse_unsigned(text, end, base,
						      &negative, &overflow);
	unsigned long long limit = negative ?
		(unsigned long long)LLONG_MAX + 1ULL : (unsigned long long)LLONG_MAX;

	if (magnitude > limit || overflow) {
		errno = ERANGE;
		return negative ? LLONG_MIN : LLONG_MAX;
	}
	return negative ? -(long long)magnitude : (long long)magnitude;
}

unsigned long long strtoull(const char *text, char **end, int base)
{
	int negative, overflow;
	int saved_errno = errno;
	unsigned long long magnitude = parse_unsigned(text, end, base,
						      &negative, &overflow);
	int bad = end && *end == text;

	if (!bad || overflow)
		errno = saved_errno;
	if (bad && base != 0 && (base < 2 || base > 36)) {
		errno = EINVAL;
		return 0;
	}
	return overflow ? ULLONG_MAX : magnitude;
}

int atoi(const char *text)
{
	return (int)strtol(text, 0, 10);
}

long atol(const char *text)
{
	return strtol(text, 0, 10);
}

long long atoll(const char *text)
{
	return strtoll(text, 0, 10);
}

static void swap_bytes(unsigned char *a, unsigned char *b, size_t size)
{
	while (size--) {
		unsigned char t = *a;

		*a++ = *b;
		*b++ = t;
	}
}

static void sift_down(unsigned char *base, size_t start, size_t count,
		      size_t size, int (*compare)(const void *, const void *))
{
	size_t root = start;

	for (;;) {
		size_t child = root * 2 + 1;
		size_t pick;

		if (child >= count)
			return;
		pick = child;
		if (child + 1 < count &&
		    compare(base + child * size, base + (child + 1) * size) < 0)
			pick = child + 1;
		if (compare(base + root * size, base + pick * size) >= 0)
			return;
		swap_bytes(base + root * size, base + pick * size, size);
		root = pick;
	}
}

void qsort(void *base, size_t count, size_t size,
	   int (*compare)(const void *, const void *))
{
	unsigned char *bytes = base;
	size_t start;
	size_t end;

	if (count < 2 || !size)
		return;
	start = count / 2;
	while (start > 0) {
		start--;
		sift_down(bytes, start, count, size, compare);
	}
	end = count - 1;
	while (end > 0) {
		swap_bytes(bytes, bytes + end * size, size);
		end--;
		sift_down(bytes, 0, end + 1, size, compare);
	}
}

void *bsearch(const void *key, const void *base, size_t count, size_t size,
	      int (*compare)(const void *, const void *))
{
	const unsigned char *bytes = base;
	size_t lo = 0;
	size_t hi = count;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		const void *item = bytes + mid * size;
		int cmp = compare(key, item);

		if (cmp == 0)
			return (void *)item;
		if (cmp < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	return 0;
}

#define ENV_MAX 32
#define ENV_NAME_MAX 128
#define ENV_VALUE_MAX 1024

static char *env_entries[ENV_MAX + 1];
char **environ = env_entries;
static int env_ready;

static void env_init(void)
{
	if (env_ready)
		return;
	env_ready = 1;
	env_entries[0] = 0;
}

static int env_name_len(const char *name)
{
	size_t i = 0;

	if (!name || !*name)
		return -1;
	while (name[i]) {
		if (name[i] == '=')
			return -1;
		i++;
		if (i > ENV_NAME_MAX)
			return -1;
	}
	return (int)i;
}

static int env_find(const char *name, int nlen)
{
	env_init();
	for (int i = 0; env_entries[i]; i++) {
		if (strncmp(env_entries[i], name, (size_t)nlen) == 0 &&
		    env_entries[i][nlen] == '=')
			return i;
	}
	return -1;
}

char *getenv(const char *name)
{
	int nlen = env_name_len(name);
	int idx;

	if (nlen < 0)
		return 0;
	idx = env_find(name, nlen);
	if (idx < 0)
		return 0;
	return env_entries[idx] + nlen + 1;
}

int setenv(const char *name, const char *value, int overwrite)
{
	int nlen = env_name_len(name);
	int vlen;
	int idx;
	char *entry;

	if (nlen < 0 || !value) {
		errno = EINVAL;
		return -1;
	}
	vlen = (int)strlen(value);
	if (vlen > ENV_VALUE_MAX) {
		errno = E2BIG;
		return -1;
	}
	env_init();
	idx = env_find(name, nlen);
	if (idx >= 0 && !overwrite)
		return 0;
	entry = malloc((size_t)(nlen + 1 + vlen + 1));
	if (!entry) {
		errno = ENOMEM;
		return -1;
	}
	memcpy(entry, name, (size_t)nlen);
	entry[nlen] = '=';
	memcpy(entry + nlen + 1, value, (size_t)vlen + 1);
	if (idx >= 0) {
		free(env_entries[idx]);
		env_entries[idx] = entry;
		return 0;
	}
	for (idx = 0; idx < ENV_MAX; idx++) {
		if (!env_entries[idx]) {
			env_entries[idx] = entry;
			env_entries[idx + 1] = 0;
			return 0;
		}
	}
	free(entry);
	errno = ENOMEM;
	return -1;
}

int unsetenv(const char *name)
{
	int nlen = env_name_len(name);
	int idx;

	if (nlen < 0) {
		errno = EINVAL;
		return -1;
	}
	env_init();
	idx = env_find(name, nlen);
	if (idx < 0)
		return 0;
	free(env_entries[idx]);
	for (; env_entries[idx]; idx++)
		env_entries[idx] = env_entries[idx + 1];
	return 0;
}

static unsigned long long rand_state = 1;

int rand(void)
{
	rand_state = rand_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (int)((rand_state >> 33) & RAND_MAX);
}

void srand(unsigned int seed)
{
	rand_state = seed;
}

static int is_space_char(int c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
	       c == '\f' || c == '\v';
}

double strtod(const char *text, char **end)
{
	const char *p = text;
	int neg = 0;
	long double value = 0.0L;
	int digits = 0, any = 0, exp10 = 0;
	long double scale;

	if (!p) {
		if (end)
			*end = 0;
		return 0.0;
	}
	while (is_space_char((unsigned char)*p))
		p++;
	if (*p == '+' || *p == '-') {
		neg = *p == '-';
		p++;
	}
	if ((p[0] == 'i' || p[0] == 'I') &&
	    (p[1] == 'n' || p[1] == 'N') &&
	    (p[2] == 'f' || p[2] == 'F')) {
		p += 3;
		if ((p[0] == 'i' || p[0] == 'I') &&
		    (p[1] == 'n' || p[1] == 'N') &&
		    (p[2] == 'i' || p[2] == 'I') &&
		    (p[3] == 't' || p[3] == 'T') &&
		    (p[4] == 'y' || p[4] == 'Y'))
			p += 5;
		if (end)
			*end = (char *)p;
		value = 1.0L / 0.0L;
		return neg ? -value : value;
	}
	if ((p[0] == 'n' || p[0] == 'N') &&
	    (p[1] == 'a' || p[1] == 'A') &&
	    (p[2] == 'n' || p[2] == 'N')) {
		p += 3;
		if (*p == '(') {
			const char *q = p + 1;

			while ((*q >= '0' && *q <= '9') ||
			       (*q >= 'a' && *q <= 'z') ||
			       (*q >= 'A' && *q <= 'Z') || *q == '_')
				q++;
			if (*q == ')')
				p = q + 1;
		}
		if (end)
			*end = (char *)p;
		value = 0.0L / 0.0L;
		return neg ? -value : value;
	}
	while (*p >= '0' && *p <= '9') {
		any = 1;
		if (digits < 18) {
			value = value * 10.0L + (long double)(*p - '0');
			digits++;
		} else {
			exp10++;
		}
		p++;
	}
	if (*p == '.') {
		p++;
		while (*p >= '0' && *p <= '9') {
			any = 1;
			if (digits < 18) {
				value = value * 10.0L + (long double)(*p - '0');
				digits++;
				exp10--;
			}
			p++;
		}
	}
	if (!any) {
		if (end)
			*end = (char *)text;
		return 0.0;
	}
	if (*p == 'e' || *p == 'E') {
		const char *save = p;
		int eneg = 0, ev = 0, edig = 0;

		p++;
		if (*p == '+' || *p == '-') {
			eneg = *p == '-';
			p++;
		}
		while (*p >= '0' && *p <= '9') {
			edig = 1;
			if (ev < 100000)
				ev = ev * 10 + (*p - '0');
			p++;
		}
		if (!edig) {
			p = save;
		} else {
			exp10 += eneg ? -ev : ev;
		}
	}
	scale = 1.0L;
	if (exp10 > 0) {
		for (int i = 0; i < exp10; i++)
			scale *= 10.0L;
		value *= scale;
	} else if (exp10 < 0) {
		int e = exp10 < -5000 ? 5000 : -exp10;

		for (int i = 0; i < e; i++)
			scale *= 10.0L;
		value /= scale;
	}
	if (neg)
		value = -value;
	if (end)
		*end = (char *)p;
	return (double)value;
}

float strtof(const char *text, char **end)
{
	return (float)strtod(text, end);
}

long double strtold(const char *text, char **end)
{
	return (long double)strtod(text, end);
}

long strtol_l(const char *text, char **end, int base, locale_t loc)
{
	(void)loc;
	return strtol(text, end, base);
}

unsigned long strtoul_l(const char *text, char **end, int base, locale_t loc)
{
	(void)loc;
	return strtoul(text, end, base);
}

long long strtoll_l(const char *text, char **end, int base, locale_t loc)
{
	(void)loc;
	return strtoll(text, end, base);
}

unsigned long long strtoull_l(const char *text, char **end, int base, locale_t loc)
{
	(void)loc;
	return strtoull(text, end, base);
}

double strtod_l(const char *text, char **end, locale_t loc)
{
	(void)loc;
	return strtod(text, end);
}

float strtof_l(const char *text, char **end, locale_t loc)
{
	(void)loc;
	return strtof(text, end);
}

long double strtold_l(const char *text, char **end, locale_t loc)
{
	(void)loc;
	return strtold(text, end);
}

void *reallocarray(void *ptr, size_t nmemb, size_t size)
{
	if (size && nmemb > (size_t)-1 / size) {
		errno = ENOMEM;
		return 0;
	}
	return realloc(ptr, nmemb * size);
}
