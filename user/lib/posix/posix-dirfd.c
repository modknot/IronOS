/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>

#define POSIX_DIR_MAX 32
#define POSIX_DIR_PATH 1024

struct posix_dir_slot {
	int used;
	int refs;
	char path[POSIX_DIR_PATH];
};

static struct posix_dir_slot dir_slots[POSIX_DIR_MAX];

static struct posix_dir_slot *dir_slot(long handle)
{
	if (handle < 0 || handle >= POSIX_DIR_MAX || !dir_slots[handle].used)
		return 0;
	return &dir_slots[handle];
}

int posix_dir_alloc(const char *path)
{
	int i;
	size_t len;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
	len = strlen(path);
	if (!len || len >= POSIX_DIR_PATH) {
		errno = len ? ENAMETOOLONG : ENOENT;
		return -1;
	}
	for (i = 0; i < POSIX_DIR_MAX; i++) {
		if (dir_slots[i].used)
			continue;
		dir_slots[i].used = 1;
		dir_slots[i].refs = 1;
		memcpy(dir_slots[i].path, path, len + 1);
		return i;
	}
	errno = EMFILE;
	return -1;
}

int posix_dir_addref(long handle)
{
	struct posix_dir_slot *slot = dir_slot(handle);

	if (!slot)
		return -1;
	slot->refs++;
	return 0;
}

int posix_dir_release(long handle)
{
	struct posix_dir_slot *slot = dir_slot(handle);

	if (!slot)
		return 0;
	if (--slot->refs <= 0)
		memset(slot, 0, sizeof(*slot));
	return 0;
}

const char *posix_dir_path(long handle)
{
	struct posix_dir_slot *slot = dir_slot(handle);

	return slot ? slot->path : 0;
}

int posix_at_path(int dirfd, const char *path, char *out, size_t outsz)
{
	const char *base;
	size_t blen;
	size_t plen;
	size_t need;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
	if (path[0] == '/' || dirfd == AT_FDCWD) {
		if (strlen(path) >= outsz) {
			errno = ENAMETOOLONG;
			return -1;
		}
		strcpy(out, path);
		return 0;
	}
	{
		long handle = 0;
		int kind = posix_fd_kind(dirfd, &handle);

		if (kind == POSIX_FD_NONE) {
			errno = EBADF;
			return -1;
		}
		if (kind != POSIX_FD_DIR) {
			errno = ENOTDIR;
			return -1;
		}
		base = posix_dir_path(handle);
	}
	if (!base) {
		errno = EBADF;
		return -1;
	}
	blen = strlen(base);
	plen = strlen(path);
	need = blen + plen + 2;
	if (need > outsz) {
		errno = ENAMETOOLONG;
		return -1;
	}
	memcpy(out, base, blen);
	if (blen && base[blen - 1] != '/')
		out[blen++] = '/';
	memcpy(out + blen, path, plen + 1);
	return 0;
}