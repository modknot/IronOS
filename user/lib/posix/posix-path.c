/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int access(const char *path, int mode)
{
	struct stat st;
	unsigned int bits = 0;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
	if (stat(path, &st) < 0)
		return -1;
	if (mode == F_OK)
		return 0;
	if (st.st_uid == 0) {
		bits = (st.st_mode >> 6) & 7;
	} else {
		bits = (st.st_mode >> 3) & 7;
	}
	if ((mode & X_OK) && !(bits & 1)) {
		errno = EACCES;
		return -1;
	}
	if ((mode & W_OK) && !(bits & 2)) {
		errno = EACCES;
		return -1;
	}
	if ((mode & R_OK) && !(bits & 4)) {
		errno = EACCES;
		return -1;
	}
	return 0;
}

int faccessat(int dirfd, const char *path, int mode, int flags)
{
	char resolved[1024];

	(void)flags;
	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	return access(resolved, mode);
}

int chown(const char *path, uid_t owner, gid_t group)
{
	long ret;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_chown(path, owner, group);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return 0;
}

char *realpath(const char *path, char *resolved)
{
	char work[PATH_MAX];
	char out[PATH_MAX];
	char cwd[PATH_MAX];
	size_t len = 0;
	int pos = 0;
	const char *p;

	if (!path) {
		errno = EFAULT;
		return 0;
	}
	if (path[0] == '/') {
		if (strlen(path) >= sizeof(work)) {
			errno = ENAMETOOLONG;
			return 0;
		}
		strcpy(work, path);
	} else {
		if (!getcwd(cwd, sizeof(cwd)))
			return 0;
		if (strlen(cwd) + 1 + strlen(path) >= sizeof(work)) {
			errno = ENAMETOOLONG;
			return 0;
		}
		strcpy(work, cwd);
		strcat(work, "/");
		strcat(work, path);
	}
	out[pos++] = '/';
	p = work;
	while (*p) {
		const char *start;
		size_t n;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		start = p;
		while (*p && *p != '/')
			p++;
		n = (size_t)(p - start);
		if (n == 1 && start[0] == '.')
			continue;
		if (n == 2 && start[0] == '.' && start[1] == '.') {
			while (pos > 1 && out[pos - 1] != '/')
				pos--;
			if (pos > 1)
				pos--;
			continue;
		}
		if (pos > 1)
			out[pos++] = '/';
		if (pos + (int)n >= (int)sizeof(out)) {
			errno = ENAMETOOLONG;
			return 0;
		}
		memcpy(out + pos, start, n);
		pos += (int)n;
	}
	out[pos] = '\0';
	len = (size_t)pos;
	{
		struct stat st;

		if (stat(out, &st) < 0)
			return 0;
	}
	if (!resolved) {
		resolved = malloc(len + 1);
		if (!resolved) {
			errno = ENOMEM;
			return 0;
		}
	}
	memcpy(resolved, out, len + 1);
	return resolved;
}
