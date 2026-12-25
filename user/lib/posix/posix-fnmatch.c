/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <ctype.h>
#include <fnmatch.h>
#include <string.h>

static int fold(int c, int flags)
{
	return (flags & FNM_CASEFOLD) ? tolower((unsigned char)c) : c;
}

static int chr_equal(int a, int b, int flags)
{
	return fold(a, flags) == fold(b, flags);
}

static int bracket_match(const char **pp, int c, int flags)
{
	const char *p = *pp + 1;
	int negate = 0;
	int matched = 0;
	int first = 1;

	if (*p == '!' || *p == '^') {
		negate = 1;
		p++;
	}
	while (*p && *p != ']') {
		if (*p == '[' && p[1] == ':') {
			const char *cls = p + 2;
			const char *end = cls;

			while (*end && !(end[0] == ':' && end[1] == ']'))
				end++;
			if (!*end)
				break;
			{
				char name[16];
				size_t n = (size_t)(end - cls);
				int hit = 0;
				unsigned char uc = (unsigned char)c;

				if (n >= sizeof(name))
					n = sizeof(name) - 1;
				memcpy(name, cls, n);
				name[n] = 0;
				if (strcmp(name, "alpha") == 0)
					hit = isalpha(uc);
				else if (strcmp(name, "alnum") == 0)
					hit = isalnum(uc);
				else if (strcmp(name, "digit") == 0)
					hit = isdigit(uc);
				else if (strcmp(name, "space") == 0)
					hit = isspace(uc);
				else if (strcmp(name, "lower") == 0)
					hit = islower(uc);
				else if (strcmp(name, "upper") == 0)
					hit = isupper(uc);
				else if (strcmp(name, "xdigit") == 0)
					hit = isxdigit(uc);
				else if (strcmp(name, "punct") == 0)
					hit = ispunct(uc);
				else if (strcmp(name, "print") == 0)
					hit = isprint(uc);
				else if (strcmp(name, "graph") == 0)
					hit = isgraph(uc);
				else if (strcmp(name, "cntrl") == 0)
					hit = iscntrl(uc);
				else if (strcmp(name, "blank") == 0)
					hit = (uc == ' ' || uc == '\t');
				if (hit)
					matched = 1;
			}
			p = end + 2;
			first = 0;
			continue;
		}
		if (!(flags & FNM_NOESCAPE) && *p == '\\' && p[1])
			p++;
		if (p[1] == '-' && p[2] && p[2] != ']') {
			unsigned char lo = (unsigned char)*p;
			unsigned char hi = (unsigned char)p[2];
			unsigned char cc = (unsigned char)c;

			if (flags & FNM_CASEFOLD) {
				lo = (unsigned char)tolower(lo);
				hi = (unsigned char)tolower(hi);
				cc = (unsigned char)tolower(cc);
			}
			if (cc >= lo && cc <= hi)
				matched = 1;
			p += 3;
		} else {
			if (chr_equal((unsigned char)*p, (unsigned char)c, flags))
				matched = 1;
			p++;
		}
		first = 0;
		(void)first;
	}
	if (*p != ']')
		return 0;
	*pp = p + 1;
	return negate ? !matched : matched;
}

static int match_impl(const char *pat, const char *str, int flags,
		      int at_start)
{
	const char *p = pat;
	const char *s = str;
	int leading_period = (flags & FNM_PERIOD) && at_start && *s == '.';

	while (*p) {
		if (*p == '*') {
			while (*p == '*')
				p++;
			if (leading_period)
				return FNM_NOMATCH;
			for (const char *t = s; ; t++) {
				if ((flags & FNM_PATHNAME) && *t == '/')
					break;
				if (match_impl(p, t, flags, 0) == 0)
					return 0;
				if (!*t)
					break;
			}
			return FNM_NOMATCH;
		}
		if (!*s)
			return FNM_NOMATCH;
		if ((flags & FNM_PATHNAME) && *s == '/') {
			if (*p == '/') {
				p++;
				s++;
				at_start = 1;
				continue;
			}
			return FNM_NOMATCH;
		}
		if (*p == '?') {
			p++;
			s++;
			at_start = 0;
			continue;
		}
		if (*p == '[') {
			const char *save = p;

			if (*s == '/' && (flags & FNM_PATHNAME))
				return FNM_NOMATCH;
			if (!bracket_match(&p, (unsigned char)*s, flags)) {
				(void)save;
				return FNM_NOMATCH;
			}
			s++;
			at_start = 0;
			continue;
		}
		if (!(flags & FNM_NOESCAPE) && *p == '\\' && p[1])
			p++;
		if (!chr_equal((unsigned char)*p, (unsigned char)*s, flags))
			return FNM_NOMATCH;
		p++;
		s++;
		at_start = 0;
	}
	if (!(flags & FNM_LEADING_DIR)) {
		if (*s)
			return FNM_NOMATCH;
	} else if (*s && *s != '/') {
		return FNM_NOMATCH;
	}
	return 0;
}

int fnmatch(const char *pattern, const char *string, int flags)
{
	if (!pattern || !string)
		return FNM_NOMATCH;
	return match_impl(pattern, string, flags, 1);
}
