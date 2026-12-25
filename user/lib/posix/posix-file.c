/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string.h>
#include <ironos/version.h>
#include <sys/utsname.h>

static void fill_stat(struct stat *out, const struct ironos_stat *in,
		      int is_fifo)
{
	memset(out, 0, sizeof(*out));
	out->st_ino = in->ino;
	out->st_mode = is_fifo ? S_IFIFO : in->mode;
	out->st_nlink = 1;
	out->st_uid = in->uid;
	out->st_gid = in->gid;
	out->st_size = (off_t)in->size;
	out->st_blksize = 4096;
	out->st_blocks = (in->size + 511) / 512;
}

int open(const char *path, int flags, ...)
{
	unsigned int nflags = 0;
	long fd;
	int acc = flags & O_ACCMODE;

	if (acc == O_RDONLY)
		nflags |= IRONOS_OPEN_READ;
	else if (acc == O_WRONLY)
		nflags |= IRONOS_OPEN_WRITE;
	else if (acc == O_RDWR)
		nflags |= IRONOS_OPEN_READ | IRONOS_OPEN_WRITE;
	else {
		errno = EINVAL;
		return -1;
	}
	if (flags & O_CREAT)
		nflags |= IRONOS_OPEN_CREATE;
	if (flags & O_TRUNC)
		nflags |= IRONOS_OPEN_TRUNC;
	if (flags & O_EXCL) {
		struct ironos_stat st;

		if (ironos_stat(path, &st) >= 0) {
			errno = EEXIST;
			return -1;
		}
	}
	fd = ironos_file_open(path, nflags);
	if (fd < 0) {
		errno = (int)(-fd);
		return -1;
	}
	if (flags & O_APPEND)
		(void)ironos_file_seek(fd, 0, IRONOS_SEEK_END);
	return (int)fd;
}

int openat(int dirfd, const char *path, int flags, ...)
{
	if (!path) {
		errno = EFAULT;
		return -1;
	}
	if (path[0] == '/' || dirfd == AT_FDCWD)
		return open(path, flags);
	errno = ENOSYS;
	return -1;
}

int fcntl(int fd, int cmd, ...)
{
	switch (cmd) {
	case F_GETFD:
		return 0;
	case F_SETFD:
		return 0;
	case F_DUPFD:
		return dup(fd);
	case F_GETFL:
		errno = ENOSYS;
		return -1;
	default:
		errno = EINVAL;
		return -1;
	}
	(void)fd;
}

ssize_t read(int fd, void *buf, size_t count)
{
	return (ssize_t)posix_ret(ironos_file_read(fd, buf, count));
}

ssize_t write(int fd, const void *buf, size_t count)
{
	return (ssize_t)posix_ret(ironos_file_write(fd, buf, count));
}

int close(int fd)
{
	return (int)posix_ret(ironos_file_close(fd));
}

off_t lseek(int fd, off_t offset, int whence)
{
	int nw;

	if (whence == SEEK_SET)
		nw = IRONOS_SEEK_SET;
	else if (whence == SEEK_CUR)
		nw = IRONOS_SEEK_CUR;
	else if (whence == SEEK_END)
		nw = IRONOS_SEEK_END;
	else {
		errno = EINVAL;
		return -1;
	}
	return (off_t)posix_ret(ironos_file_seek(fd, (long)offset, nw));
}

int fsync(int fd)
{
	return (int)posix_ret(ironos_fsync(fd));
}

int unlink(const char *path)
{
	return (int)posix_ret(ironos_unlink(path));
}

int rmdir(const char *path)
{
	return (int)posix_ret(ironos_rmdir(path));
}

int mkdir(const char *path, mode_t mode)
{
	(void)mode;
	return (int)posix_ret(ironos_mkdir(path));
}

int chdir(const char *path)
{
	return (int)posix_ret(ironos_chdir(path));
}

char *getcwd(char *buf, size_t size)
{
	long ret;

	if (!buf || !size) {
		errno = EINVAL;
		return 0;
	}
	ret = ironos_getcwd(buf, size);
	if (ret < 0) {
		errno = (int)(-ret);
		return 0;
	}
	return buf;
}

int dup(int oldfd)
{
	return (int)posix_ret(ironos_dup(oldfd));
}

int dup2(int oldfd, int newfd)
{
	return (int)posix_ret(ironos_dup2(oldfd, newfd));
}

int pipe(int fds[2])
{
	int kfds[2];
	long ret;

	if (!fds) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_pipe(kfds);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	fds[0] = kfds[0];
	fds[1] = kfds[1];
	return 0;
}

int stat(const char *path, struct stat *out)
{
	struct ironos_stat kst;
	long ret;

	if (!out) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_stat(path, &kst);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	fill_stat(out, &kst, 0);
	return 0;
}

int lstat(const char *path, struct stat *out)
{
	return stat(path, out);
}

int fstat(int fd, struct stat *out)
{
	struct ironos_stat kst;
	long ret;

	if (!out) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_fstat(fd, &kst);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	fill_stat(out, &kst, (kst.mode & S_IFMT) == S_IFIFO);
	return 0;
}

int chmod(const char *path, mode_t mode)
{
	return (int)posix_ret(ironos_chmod(path, mode));
}

mode_t umask(mode_t mask)
{
	return (mode_t)ironos_umask(mask);
}

unsigned int sleep(unsigned int seconds)
{
	while (seconds) {
		unsigned int chunk = seconds > 1 ? 1 : seconds;

		ironos_sleep((unsigned long)chunk * 1000UL);
		seconds -= chunk;
	}
	return 0;
}

int usleep(unsigned int usec)
{
	unsigned long ms = (usec + 999UL) / 1000UL;

	if (!ms)
		ms = 1;
	ironos_sleep(ms);
	return 0;
}

pid_t getpid(void)
{
	return (pid_t)ironos_getpid();
}

int gettid(void)
{
	return ironos_gettid();
}

pid_t getppid(void)
{
	struct ironos_proc_info info[64];
	size_t n = sizeof(info) / sizeof(info[0]);
	long got = ironos_procs(info, n);
	pid_t self = getpid();

	if (got <= 0)
		return 0;
	for (long i = 0; i < got && i < (long)n; i++)
		if (info[i].pid == (unsigned int)self)
			return (pid_t)info[i].parent_pid;
	return 0;
}

int getpagesize(void)
{
	return 4096;
}

long sysconf(int name)
{
	switch (name) {
	case _SC_PAGESIZE:
		return 4096;
	case _SC_NPROCESSORS_ONLN:
		return 1;
	default:
		errno = EINVAL;
		return -1;
	}
}

int isatty(int fd)
{
	return fd >= 0 && fd <= 2;
}

ssize_t readlink(const char *path, char *buf, size_t size)
{
	(void)path;
	(void)buf;
	(void)size;
	errno = EINVAL;
	return -1;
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
