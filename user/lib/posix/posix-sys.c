/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <string.h>
#include <ironos/version.h>
#include <sys/utsname.h>
int getpagesize(void)
{
	return 4096;
}

long sysconf(int name)
{
	struct ironos_sysinfo si;

	switch (name) {
	case _SC_ARG_MAX:
		return 4096;
	case _SC_CHILD_MAX:
		return 1;
	case _SC_NPROCESSORS_CONF:
	case _SC_NPROCESSORS_ONLN:
		if (ironos_sysinfo(&si) < 0 || !si.cpu_count)
			return 1;
		return (long)si.cpu_count;
	case _SC_CLK_TCK:
		return 100;
	case _SC_NGROUPS_MAX:
		return 8;
	case _SC_OPEN_MAX:
		return 64;
	case _SC_STREAM_MAX:
		return 64;
	case _SC_TZNAME_MAX:
		return 6;
	case _SC_JOB_CONTROL:
	case _SC_SAVED_IDS:
		return 1;
	case _SC_VERSION:
		return 200809;
	case _SC_PAGESIZE:
		return 4096;
	case _SC_PHYS_PAGES:
	case _SC_AVPHYS_PAGES:
		if (ironos_sysinfo(&si) < 0)
			return 65536;
		if (name == _SC_PHYS_PAGES)
			return si.total_mem ? (long)(si.total_mem / 4096) : 65536;
		return si.free_mem ? (long)(si.free_mem / 4096) : 32768;
	case _SC_THREAD_STACK_MIN:
		return 16384;
	case _SC_SEM_VALUE_MAX:
		return 32767;
	case _SC_HOST_NAME_MAX:
		return 64;
	default:
		errno = EINVAL;
		return -1;
	}
}

int isatty(int fd)
{
	int kind = posix_fd_kind(fd, 0);

	if (kind == POSIX_FD_CONSOLE_IN || kind == POSIX_FD_CONSOLE_OUT)
		return 1;
	errno = kind == POSIX_FD_NONE ? EBADF : ENOTTY;
	return 0;
}

int posix_fallocate(int fd, off_t offset, off_t len)
{
	struct stat st;
	off_t end;

	if (offset < 0 || len <= 0)
		return EINVAL;
	if (offset > (off_t)0x7fffffffffffffffLL - len)
		return EFBIG;
	end = offset + len;
	if (fstat(fd, &st) < 0)
		return errno;
	if (!S_ISREG(st.st_mode))
		return ENODEV;
	if (st.st_size >= end)
		return 0;
	if (ftruncate(fd, end) < 0)
		return errno;
	return 0;
}

int fallocate(int fd, int mode, off_t offset, off_t len)
{
	struct stat st;
	off_t end;

	if (mode & ~FALLOC_FL_KEEP_SIZE)
		return (int)posix_ret(-EOPNOTSUPP);
	if (mode & FALLOC_FL_KEEP_SIZE)
		return (int)posix_ret(-EOPNOTSUPP);
	if (offset < 0 || len <= 0)
		return (int)posix_ret(-EINVAL);
	if (offset > (off_t)0x7fffffffffffffffLL - len)
		return (int)posix_ret(-EFBIG);
	end = offset + len;
	if (fstat(fd, &st) < 0)
		return -1;
	if (!S_ISREG(st.st_mode))
		return (int)posix_ret(-ENODEV);
	if (st.st_size >= end)
		return 0;
	return ftruncate(fd, end);
}

ssize_t readlink(const char *path, char *buf, size_t size)
{
	if (!path) {
		errno = EFAULT;
		return -1;
	}
	return (ssize_t)posix_ret(ironos_readlink(path, buf, size));
}

int link(const char *oldpath, const char *newpath)
{
	(void)oldpath;
	(void)newpath;
	errno = EOPNOTSUPP;
	return -1;
}

int symlink(const char *target, const char *linkpath)
{
	long ret = ironos_symlink(target, linkpath);

	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return 0;
}

int unlinkat(int dirfd, const char *path, int flags)
{
	char resolved[1024];

	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	if (flags & 0x200)
		return rmdir(resolved);
	return unlink(resolved);
}

void _exit(int status)
{
	ironos_exit_code(status);
}

int uname(struct utsname *out)
{
	if (!out) {
		errno = EFAULT;
		return -1;
	}
	memset(out, 0, sizeof(*out));
	strncpy(out->sysname, "IronOS", sizeof(out->sysname) - 1);
	strncpy(out->nodename, "ironos", sizeof(out->nodename) - 1);
	strncpy(out->release, IRONOS_VERSION, sizeof(out->release) - 1);
	strncpy(out->version, "#1 " IRONOS_VERSION, sizeof(out->version) - 1);
	strncpy(out->machine, "x86_64", sizeof(out->machine) - 1);
	return 0;
}

long pathconf(const char *path, int name)
{
	struct stat st;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
	if (stat(path, &st) < 0)
		return -1;
	switch (name) {
	case _PC_NAME_MAX:
		return 255;
	case _PC_PATH_MAX:
		return 4096;
	case _PC_PIPE_BUF:
		return 1024;
	case _PC_LINK_MAX:
		return 1;
	case _PC_CHOWN_RESTRICTED:
		return 1;
	case _PC_NO_TRUNC:
		return 1;
	case _PC_VDISABLE:
		return 0;
	default:
		errno = EINVAL;
		return -1;
	}
}

long fpathconf(int fd, int name)
{
	if (posix_fd_kind(fd, 0) == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	return pathconf("/", name);
}

int fchmod(int fd, mode_t mode)
{
	(void)mode;
	if (posix_fd_kind(fd, 0) != POSIX_FD_FILE) {
		errno = EBADF;
		return -1;
	}
	return 0;
}

int fchown(int fd, uid_t owner, gid_t group)
{
	(void)owner;
	(void)group;
	if (posix_fd_kind(fd, 0) == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	return 0;
}

int fchmodat(int dirfd, const char *path, mode_t mode, int flags)
{
	char resolved[1024];

	(void)flags;
	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	return chmod(resolved, mode);
}

int fchdir(int fd)
{
	long handle = 0;
	const char *path;

	if (posix_fd_kind(fd, &handle) != POSIX_FD_DIR) {
		errno = ENOTDIR;
		return -1;
	}
	path = posix_dir_path(handle);
	if (!path) {
		errno = EBADF;
		return -1;
	}
	return (int)posix_ret(ironos_chdir(path));
}
