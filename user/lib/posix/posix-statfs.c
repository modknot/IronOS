/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <fcntl.h>
#include <unistd.h>

int statfs(const char *path, struct statfs *buf)
{
	struct ironos_statfs kst;
	long ret;

	if (!path || !buf) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_statfs(path, &kst);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	memset(buf, 0, sizeof(*buf));
	buf->f_type = kst.fs_type ? (long)kst.fs_type : 0x01021994;
	buf->f_bsize = (long)kst.block_size;
	buf->f_frsize = (long)kst.block_size;
	buf->f_blocks = kst.total_blocks;
	buf->f_bfree = kst.free_blocks;
	buf->f_bavail = kst.free_blocks;
	buf->f_files = kst.total_blocks / 4 + 16;
	buf->f_ffree = kst.free_blocks / 4 + 16;
	buf->f_namelen = 255;
	return 0;
}

int fstatfs(int fd, struct statfs *buf)
{
	if (posix_fd_kind(fd, 0) == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	return statfs("/", buf);
}

static void fill_statvfs(struct statvfs *buf, const struct statfs *st)
{
	memset(buf, 0, sizeof(*buf));
	buf->f_bsize = (unsigned long)st->f_bsize;
	buf->f_frsize = (unsigned long)st->f_frsize;
	buf->f_blocks = st->f_blocks;
	buf->f_bfree = st->f_bfree;
	buf->f_bavail = st->f_bavail;
	buf->f_files = st->f_files;
	buf->f_ffree = st->f_ffree;
	buf->f_favail = st->f_ffree;
	buf->f_fsid = (unsigned long)st->f_type;
	buf->f_namemax = (unsigned long)st->f_namelen;
}

int statvfs(const char *path, struct statvfs *buf)
{
	struct statfs st;
	int ret;

	if (!buf) {
		errno = EFAULT;
		return -1;
	}
	ret = statfs(path, &st);
	if (ret < 0)
		return -1;
	fill_statvfs(buf, &st);
	return 0;
}

int fstatvfs(int fd, struct statvfs *buf)
{
	struct statfs st;
	int ret;

	if (!buf) {
		errno = EFAULT;
		return -1;
	}
	ret = fstatfs(fd, &st);
	if (ret < 0)
		return -1;
	fill_statvfs(buf, &st);
	return 0;
}

int flock(int fd, int operation)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);
	long ret;

	if (kind != POSIX_FD_FILE) {
		errno = kind == POSIX_FD_NONE ? EBADF : EBADF;
		return -1;
	}
	ret = ironos_flock(handle, operation);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return 0;
}

int utimensat(int dirfd, const char *path, const struct timespec times[2],
	      int flags)
{
	struct stat st;

	(void)flags;
	if (dirfd != AT_FDCWD && path && path[0] != '/') {
		errno = ENOSYS;
		return -1;
	}
	if (!path) {
		errno = EFAULT;
		return -1;
	}
	if (stat(path, &st) < 0)
		return -1;
	(void)times;
	return 0;
}

int futimens(int fd, const struct timespec times[2])
{
	(void)times;
	if (posix_fd_kind(fd, 0) == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	return 0;
}

int utime(const char *path, const void *times)
{
	struct stat st;

	(void)times;
	if (!path) {
		errno = EFAULT;
		return -1;
	}
	return stat(path, &st);
}

int utimes(const char *path, const void *times)
{
	return utime(path, times);
}
