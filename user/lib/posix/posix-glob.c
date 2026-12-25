/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <glob.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

struct glob_builder {
	char **v;
	size_t n;
	size_t cap;
	int oom;
};

static void gb_add(struct glob_builder *b, const char *path)
{
	if (b->n >= b->cap) {
		size_t nc = b->cap ? b->cap * 2 : 16;
		char **nv = realloc(b->v, nc * sizeof(char *));

		if (!nv) {
			b->oom = 1;
			return;
		}
		b->v = nv;
		b->cap = nc;
	}
	b->v[b->n] = strdup(path);
	if (b->v[b->n])
		b->n++;
	else
		b->oom = 1;
}

static char *join_path(const char *prefix, const char *name)
{
	size_t pl = (prefix && *prefix) ? strlen(prefix) : 0;
	size_t nl = strlen(name);
	char *r;

	if (pl == 0) {
		r = malloc(nl + 1);
		if (r)
			memcpy(r, name, nl + 1);
		return r;
	}
	if (pl == 1 && prefix[0] == '/') {
		r = malloc(nl + 2);
		if (r) {
			r[0] = '/';
			memcpy(r + 1, name, nl + 1);
		}
		return r;
	}
	r = malloc(pl + nl + 2);
	if (!r)
		return 0;
	memcpy(r, prefix, pl);
	r[pl] = '/';
	memcpy(r + pl + 1, name, nl + 1);
	return r;
}

static int has_magic(const char *s, int flags)
{
	for (; *s; s++) {
		if (*s == '*' || *s == '?' || *s == '[')
			return 1;
		if (*s == '\\' && !(flags & GLOB_NOESCAPE) && s[1])
			s++;
	}
	return 0;
}

static int glob_walk(const char *pattern, const char *prefix, int flags,
		     struct glob_builder *b, int depth)
{
	const char *slash;
	char comp[512];
	size_t clen;
	int fmflags = (flags & GLOB_NOESCAPE) ? FNM_NOESCAPE : 0;

	if (depth > 64) {
		b->oom = 1;
		return -1;
	}
	if (!*pattern) {
		struct stat st;

		if (!prefix || !*prefix)
			return 0;
		if (stat(prefix, &st) == 0) {
			if ((flags & GLOB_MARK) && S_ISDIR(st.st_mode)) {
				char *m = malloc(strlen(prefix) + 2);

				if (m) {
					strcpy(m, prefix);
					strcat(m, "/");
					gb_add(b, m);
					free(m);
				} else {
					b->oom = 1;
				}
			} else {
				gb_add(b, prefix);
			}
		}
		return 0;
	}
	slash = strchr(pattern, '/');
	clen = slash ? (size_t)(slash - pattern) : strlen(pattern);
	if (clen == 0) {
		return glob_walk(pattern + 1, prefix, flags, b, depth);
	}
	if (clen >= sizeof(comp))
		return 0;
	memcpy(comp, pattern, clen);
	comp[clen] = 0;
	if (slash) {
		const char *rest = slash;

		while (*rest == '/')
			rest++;
		if (!has_magic(comp, flags)) {
			char *next = join_path(prefix, comp);

			if (!next) {
				b->oom = 1;
				return -1;
			}
			glob_walk(rest, next, flags, b, depth + 1);
			free(next);
			return b->oom ? -1 : 0;
		}
		{
			const char *dirpath = (prefix && *prefix) ? prefix : ".";
			DIR *d = opendir(dirpath);

			if (!d) {
				if ((flags & GLOB_ERR) && errno != ENOENT)
					return -1;
				return 0;
			}
			for (;;) {
				struct dirent *de = readdir(d);
				char *child;

				if (!de)
					break;
				if (de->d_name[0] == '.' && comp[0] != '.' &&
				    !(flags & GLOB_PERIOD))
					continue;
				if (fnmatch(comp, de->d_name, fmflags))
					continue;
				child = join_path(prefix, de->d_name);
				if (!child) {
					b->oom = 1;
					break;
				}
				glob_walk(rest, child, flags, b, depth + 1);
				free(child);
			}
			closedir(d);
			return b->oom ? -1 : 0;
		}
	}
	if (!has_magic(comp, flags)) {
		char *full = join_path(prefix, comp);

		if (!full) {
			b->oom = 1;
			return -1;
		}
		if (stat(full, &(struct stat){0}) == 0)
			gb_add(b, full);
		free(full);
		return 0;
	}
	{
		const char *dirpath = (prefix && *prefix) ? prefix : ".";
		DIR *d = opendir(dirpath);

		if (!d) {
			if ((flags & GLOB_ERR) && errno != ENOENT)
				return -1;
			return 0;
		}
		for (;;) {
			struct dirent *de = readdir(d);
			struct stat st;
			char *full;

			if (!de)
				break;
			if (de->d_name[0] == '.' && comp[0] != '.' &&
			    !(flags & GLOB_PERIOD))
				continue;
			if (fnmatch(comp, de->d_name, fmflags))
				continue;
			full = join_path(prefix, de->d_name);
			if (!full) {
				b->oom = 1;
				break;
			}
			if ((flags & GLOB_MARK) && stat(full, &st) == 0 &&
			    S_ISDIR(st.st_mode)) {
				char *m = malloc(strlen(full) + 2);

				if (m) {
					strcpy(m, full);
					strcat(m, "/");
					free(full);
					full = m;
				}
			}
			gb_add(b, full);
			free(full);
		}
		closedir(d);
		return b->oom ? -1 : 0;
	}
}

static void gb_free(struct glob_builder *b)
{
	for (size_t i = 0; i < b->n; i++)
		free(b->v[i]);
	free(b->v);
}

int glob(const char *pattern, int flags,
	 int (*errfunc)(const char *epath, int eerrno), glob_t *pglob)
{
	struct glob_builder b;
	size_t offs = (flags & GLOB_DOOFFS) ? pglob->gl_offs : 0;
	int append = (flags & GLOB_APPEND) != 0;
	const char *pat = pattern;
	const char *prefix = "";
	int rc;

	(void)errfunc;
	if (!pattern || !pglob)
		return GLOB_NOSPACE;
	if (pat[0] == '/') {
		prefix = "/";
		while (*pat == '/')
			pat++;
	}
	memset(&b, 0, sizeof(b));
	rc = glob_walk(pat, prefix, flags, &b, 0);
	if (b.oom) {
		gb_free(&b);
		return GLOB_NOSPACE;
	}
	if (rc < 0 || b.n == 0) {
		gb_free(&b);
		if (rc < 0)
			return GLOB_ABORTED;
		if (flags & GLOB_NOCHECK) {
			size_t oldc = append ? pglob->gl_pathc : 0;
			char **nv = malloc((offs + oldc + 2) * sizeof(char *));
			char *dup = strdup(pattern);

			if (!nv || !dup) {
				free(nv);
				free(dup);
				return GLOB_NOSPACE;
			}
			memset(nv, 0, (offs + oldc + 2) * sizeof(char *));
			if (append && pglob->gl_pathv) {
				for (size_t i = 0; i < oldc; i++)
					nv[offs + i] = pglob->gl_pathv[offs + i];
				free(pglob->gl_pathv);
			}
			nv[offs + oldc] = dup;
			pglob->gl_pathv = nv;
			pglob->gl_pathc = oldc + 1;
			pglob->gl_offs = offs;
			return 0;
		}
		return GLOB_NOMATCH;
	}
	{
		size_t oldc = append ? pglob->gl_pathc : 0;
		size_t total = oldc + b.n;
		char **nv = malloc((offs + total + 1) * sizeof(char *));

		if (!nv) {
			gb_free(&b);
			return GLOB_NOSPACE;
		}
		memset(nv, 0, (offs + total + 1) * sizeof(char *));
		if (append && pglob->gl_pathv) {
			for (size_t i = 0; i < oldc; i++)
				nv[offs + i] = pglob->gl_pathv[offs + i];
			free(pglob->gl_pathv);
		}
		for (size_t i = 0; i < b.n; i++)
			nv[offs + oldc + i] = b.v[i];
		free(b.v);
		pglob->gl_pathv = nv;
		pglob->gl_pathc = total;
		pglob->gl_offs = offs;
	}
	return 0;
}

void globfree(glob_t *pglob)
{
	if (!pglob || !pglob->gl_pathv)
		return;
	for (size_t i = 0; i < pglob->gl_pathc; i++)
		free(pglob->gl_pathv[pglob->gl_offs + i]);
	free(pglob->gl_pathv);
	pglob->gl_pathv = 0;
	pglob->gl_pathc = 0;
}
