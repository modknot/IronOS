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
	int pfd;

	if (!path) {
		errno = EFAULT;
		return -1;
	}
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
	if (flags & O_DIRECTORY) {
		struct ironos_stat st;
		long ret = ironos_stat(path, &st);
		int idx;

		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		if ((st.mode & S_IFMT) != S_IFDIR) {
			errno = ENOTDIR;
			return -1;
		}
		if (acc != O_RDONLY || (flags & (O_CREAT | O_TRUNC))) {
			errno = EISDIR;
			return -1;
		}
		idx = posix_dir_alloc(path);
		if (idx < 0)
			return -1;
		pfd = posix_fd_install(3, POSIX_FD_DIR, idx);
		if (pfd < 0) {
			(void)posix_dir_release(idx);
			errno = EMFILE;
			return -1;
		}
		return pfd;
	}
	if (flags & O_EXCL) {
		struct ironos_stat st;

		if (ironos_stat(path, &st) >= 0) {
			errno = EEXIST;
			return -1;
		}
	}
	fd = ironos_file_open(path, nflags);
	if (fd < 0) {
		if (fd == -EISDIR && acc == O_RDONLY &&
		    !(flags & (O_CREAT | O_TRUNC)) && !(flags & O_WRONLY) &&
		    !(flags & O_RDWR)) {
			int idx = posix_dir_alloc(path);

			if (idx >= 0) {
				pfd = posix_fd_install(3, POSIX_FD_DIR, idx);

				if (pfd < 0) {
					(void)posix_dir_release(idx);
					errno = EMFILE;
					return -1;
				}
				return pfd;
			}
		}
		errno = (int)(-fd);
		return -1;
	}
	if (flags & O_APPEND)
		(void)ironos_file_seek(fd, 0, IRONOS_SEEK_END);
	pfd = posix_fd_install(3, POSIX_FD_FILE, fd);
	if (pfd < 0) {
		(void)ironos_file_close(fd);
		errno = EMFILE;
		return -1;
	}
	return pfd;
}

int openat(int dirfd, const char *path, int flags, ...)
{
	char resolved[1024];

	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	return open(resolved, flags);
}

int fcntl(int fd, int cmd, ...)
{
	va_list ap;
	long handle = 0;
	int kind;
	int arg = 0;
	int ret = -1;

	kind = posix_fd_kind(fd, &handle);
	switch (cmd) {
	case F_GETFD:
		return kind == POSIX_FD_NONE ? -1 : 0;
	case F_SETFD:
		return kind == POSIX_FD_NONE ? -1 : 0;
	case F_DUPFD:
		va_start(ap, cmd);
		arg = va_arg(ap, int);
		va_end(ap);
		(void)arg;
		return dup(fd);
	case F_GETFL:
		if (kind == POSIX_FD_NONE) {
			errno = EBADF;
			return -1;
		}
		if (kind == POSIX_FD_SOCKET)
			return O_RDWR | posix_socket_getflags(handle);
		if (kind == POSIX_FD_EVENTFD)
			return O_RDWR | posix_eventfd_getflags(handle);
		if (kind == POSIX_FD_TIMERFD)
			return O_RDONLY | posix_timerfd_getflags(handle);
		if (kind == POSIX_FD_DIR)
			return O_RDONLY | O_DIRECTORY;
		return O_RDWR;
	case F_SETFL:
		va_start(ap, cmd);
		arg = va_arg(ap, int);
		va_end(ap);
		if (kind == POSIX_FD_NONE) {
			errno = EBADF;
			return -1;
		}
		if (kind == POSIX_FD_SOCKET && posix_socket_setflags(handle, arg) == 0)
			ret = 0;
		else if (kind == POSIX_FD_EVENTFD &&
			 posix_eventfd_setflags(handle, arg) == 0)
			ret = 0;
		else if (kind == POSIX_FD_TIMERFD &&
			 posix_timerfd_setflags(handle, arg) == 0)
			ret = 0;
		else if (kind != POSIX_FD_SOCKET && kind != POSIX_FD_EVENTFD &&
			 kind != POSIX_FD_TIMERFD)
			ret = 0;
		return ret;
	case F_DUPFD_CLOEXEC:
		return dup(fd);
	case F_GETLK: {
		struct flock *fl;
		long want;
		long r;

		va_start(ap, cmd);
		fl = va_arg(ap, struct flock *);
		va_end(ap);
		if (kind != POSIX_FD_FILE) {
			errno = EBADF;
			return -1;
		}
		if (!fl) {
			errno = EFAULT;
			return -1;
		}
		if (fl->l_type == F_RDLCK) {
			want = IRONOS_LOCK_SH;
		} else if (fl->l_type == F_WRLCK) {
			want = IRONOS_LOCK_EX;
		} else {
			errno = EINVAL;
			return -1;
		}
		r = ironos_file_lock_query(handle, (int)want);
		if (r < 0) {
			errno = (int)(-r);
			return -1;
		}
		if (!r) {
			fl->l_type = F_UNLCK;
			fl->l_pid = 0;
			return 0;
		}
		fl->l_type = (r & 0xff) == IRONOS_LOCK_EX ? F_WRLCK : F_RDLCK;
		fl->l_pid = (pid_t)(r >> 8);
		return 0;
	}
	case F_SETLK:
	case F_SETLKW: {
		struct flock *fl;
		long op = 0;
		long r;

		va_start(ap, cmd);
		fl = va_arg(ap, struct flock *);
		va_end(ap);
		if (kind != POSIX_FD_FILE) {
			errno = kind == POSIX_FD_NONE ? EBADF : EBADF;
			return -1;
		}
		if (!fl) {
			errno = EFAULT;
			return -1;
		}
		if (fl->l_type == F_UNLCK)
			op = IRONOS_LOCK_UN;
		else if (fl->l_type == F_RDLCK)
			op = IRONOS_LOCK_SH;
		else if (fl->l_type == F_WRLCK)
			op = IRONOS_LOCK_EX;
		else {
			errno = EINVAL;
			return -1;
		}
		if (cmd == F_SETLK)
			op |= IRONOS_LOCK_NB;
		r = ironos_flock(handle, (int)op);
		if (r < 0) {
			errno = (int)(-r);
			return -1;
		}
		return 0;
	}
	default:
		errno = EINVAL;
		return -1;
	}
}

ssize_t read(int fd, void *buf, size_t count)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);
	long ret;

	if (!buf && count) {
		errno = EFAULT;
		return -1;
	}
	if (kind == POSIX_FD_FILE)
		return (ssize_t)posix_ret(ironos_file_read(handle, buf, count));
	if (kind == POSIX_FD_SOCKET)
		return recv(fd, buf, count, 0);
	if (kind == POSIX_FD_EVENTFD)
		return posix_eventfd_read(handle, buf, count);
	if (kind == POSIX_FD_TIMERFD)
		return posix_timerfd_read(handle, buf, count);
	if (kind == POSIX_FD_CONSOLE_IN) {
		size_t chunk = count > 248 ? 248 : count;

		ret = ironos_console_read(buf, chunk);
		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		return (ssize_t)ret;
	}
	errno = EBADF;
	return -1;
}

ssize_t write(int fd, const void *buf, size_t count)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);
	long ret;

	if (!buf && count) {
		errno = EFAULT;
		return -1;
	}
	if (kind == POSIX_FD_FILE)
		return (ssize_t)posix_ret(ironos_file_write(handle, buf, count));
	if (kind == POSIX_FD_SOCKET)
		return send(fd, buf, count, 0);
	if (kind == POSIX_FD_EVENTFD)
		return posix_eventfd_write(handle, buf, count);
	if (kind == POSIX_FD_CONSOLE_OUT) {
		ret = ironos_write(buf, count);
		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		return (ssize_t)ret;
	}
	errno = EBADF;
	return -1;
}

int close(int fd)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);

	if (kind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	posix_fd_clear(fd);
	if (kind == POSIX_FD_FILE)
		return (int)posix_ret(ironos_file_close(handle));
	if (kind == POSIX_FD_SOCKET)
		return posix_socket_release(handle);
	if (kind == POSIX_FD_EPOLL)
		return posix_epoll_release(handle);
	if (kind == POSIX_FD_EVENTFD)
		return posix_eventfd_release(handle);
	if (kind == POSIX_FD_DIR)
		return posix_dir_release(handle);
	if (kind == POSIX_FD_TIMERFD)
		return posix_timerfd_release(handle);
	return 0;
}

off_t lseek(int fd, off_t offset, int whence)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);
	int nw;

	if (kind != POSIX_FD_FILE) {
		errno = kind == POSIX_FD_NONE ? EBADF : ESPIPE;
		return -1;
	}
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
	return (off_t)posix_ret(ironos_file_seek(handle, (long)offset, nw));
}

int fsync(int fd)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);

	if (kind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	if (kind == POSIX_FD_FILE)
		return (int)posix_ret(ironos_fsync(handle));
	return 0;
}

int ftruncate(int fd, off_t length)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);

	if (kind != POSIX_FD_FILE) {
		errno = kind == POSIX_FD_NONE ? EBADF : EINVAL;
		return -1;
	}
	if (length < 0) {
		errno = EINVAL;
		return -1;
	}
	return (int)posix_ret(ironos_ftruncate(handle, (unsigned long)length));
}

int truncate(const char *path, off_t length)
{
	int fd;
	int ret;

	if (length < 0) {
		errno = EINVAL;
		return -1;
	}
	fd = open(path, O_WRONLY);
	if (fd < 0)
		return -1;
	ret = ftruncate(fd, length);
	{
		int saved = errno;

		(void)close(fd);
		errno = saved;
	}
	return ret;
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
	long handle = 0;
	int kind = posix_fd_kind(oldfd, &handle);
	int pfd;
	long newh = 0;

	if (kind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	if (kind == POSIX_FD_FILE) {
		newh = ironos_dup(handle);
		if (newh < 0) {
			errno = (int)(-newh);
			return -1;
		}
	} else if (kind == POSIX_FD_SOCKET) {
		newh = handle;
		if (posix_socket_addref(handle) < 0) {
			errno = EBADF;
			return -1;
		}
	} else if (kind == POSIX_FD_EPOLL) {
		newh = handle;
		if (posix_epoll_addref(handle) < 0) {
			errno = EBADF;
			return -1;
		}
	} else if (kind == POSIX_FD_EVENTFD) {
		newh = handle;
		if (posix_eventfd_addref(handle) < 0) {
			errno = EBADF;
			return -1;
		}
	} else if (kind == POSIX_FD_DIR) {
		newh = handle;
		if (posix_dir_addref(handle) < 0) {
			errno = EBADF;
			return -1;
		}
	} else if (kind == POSIX_FD_TIMERFD) {
		newh = handle;
		if (posix_timerfd_addref(handle) < 0) {
			errno = EBADF;
			return -1;
		}
	}
	pfd = posix_fd_install(3, kind, newh);
	if (pfd < 0) {
		if (kind == POSIX_FD_FILE)
			(void)ironos_file_close(newh);
		else if (kind == POSIX_FD_SOCKET)
			(void)posix_socket_release(newh);
		else if (kind == POSIX_FD_EPOLL)
			(void)posix_epoll_release(newh);
		else if (kind == POSIX_FD_EVENTFD)
			(void)posix_eventfd_release(newh);
		else if (kind == POSIX_FD_DIR)
			(void)posix_dir_release(newh);
		else if (kind == POSIX_FD_TIMERFD)
			(void)posix_timerfd_release(newh);
		errno = EMFILE;
		return -1;
	}
	return pfd;
}

int dup2(int oldfd, int newfd)
{
	long handle = 0;
	long oldhandle = 0;
	int kind;
	int oldkind;
	long newh = 0;

	if (newfd < 0 || newfd >= OPEN_MAX) {
		errno = EBADF;
		return -1;
	}
	kind = posix_fd_kind(newfd, &handle);
	oldkind = posix_fd_kind(oldfd, &oldhandle);
	if (oldkind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	if (oldfd == newfd)
		return newfd;
	if (oldkind == POSIX_FD_SOCKET || oldkind == POSIX_FD_EPOLL ||
	    oldkind == POSIX_FD_EVENTFD || oldkind == POSIX_FD_DIR ||
	    oldkind == POSIX_FD_TIMERFD) {
		int ar = oldkind == POSIX_FD_SOCKET ?
			posix_socket_addref(oldhandle) :
			oldkind == POSIX_FD_EPOLL ? posix_epoll_addref(oldhandle) :
			oldkind == POSIX_FD_DIR ? posix_dir_addref(oldhandle) :
			oldkind == POSIX_FD_TIMERFD ?
			posix_timerfd_addref(oldhandle) :
			posix_eventfd_addref(oldhandle);

		if (ar < 0) {
			errno = EBADF;
			return -1;
		}
		if (kind == POSIX_FD_SOCKET)
			(void)posix_socket_release(handle);
		else if (kind == POSIX_FD_FILE)
			(void)ironos_file_close(handle);
		else if (kind == POSIX_FD_EPOLL)
			(void)posix_epoll_release(handle);
		else if (kind == POSIX_FD_EVENTFD)
			(void)posix_eventfd_release(handle);
		else if (kind == POSIX_FD_DIR)
			(void)posix_dir_release(handle);
		else if (kind == POSIX_FD_TIMERFD)
			(void)posix_timerfd_release(handle);
		posix_fd_clear(newfd);
		posix_fd_assign(newfd, oldkind, oldhandle);
		return newfd;
	}
	if (kind == POSIX_FD_FILE)
		(void)ironos_file_close(handle);
	else if (kind == POSIX_FD_SOCKET)
		(void)posix_socket_release(handle);
	else if (kind == POSIX_FD_EPOLL)
		(void)posix_epoll_release(handle);
	else if (kind == POSIX_FD_EVENTFD)
		(void)posix_eventfd_release(handle);
	else if (kind == POSIX_FD_DIR)
		(void)posix_dir_release(handle);
	else if (kind == POSIX_FD_TIMERFD)
		(void)posix_timerfd_release(handle);
	posix_fd_clear(newfd);
	if (oldkind == POSIX_FD_FILE) {
		newh = ironos_dup(oldhandle);
		if (newh < 0) {
			errno = (int)(-newh);
			return -1;
		}
	}
	posix_fd_assign(newfd, oldkind, newh);
	return newfd;
}

int pipe(int fds[2])
{
	int kfds[2];
	long ret;
	int p0, p1;

	if (!fds) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_pipe(kfds);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	p0 = posix_fd_install(3, POSIX_FD_FILE, kfds[0]);
	p1 = p0 < 0 ? -1 : posix_fd_install(3, POSIX_FD_FILE, kfds[1]);
	if (p0 < 0 || p1 < 0) {
		if (p0 >= 0) {
			(void)close(p0);
			(void)ironos_file_close(kfds[1]);
		} else {
			(void)ironos_file_close(kfds[0]);
			(void)ironos_file_close(kfds[1]);
		}
		errno = EMFILE;
		return -1;
	}
	fds[0] = p0;
	fds[1] = p1;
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
	struct ironos_stat kst;
	long ret;

	if (!out) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_lstat(path, &kst);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	fill_stat(out, &kst, 0);
	return 0;
}

int fstat(int fd, struct stat *out)
{
	struct ironos_stat kst;
	long handle = 0;
	int kind;
	long ret;

	if (!out) {
		errno = EFAULT;
		return -1;
	}
	kind = posix_fd_kind(fd, &handle);
	if (kind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	if (kind == POSIX_FD_DIR) {
		const char *path = posix_dir_path(handle);

		if (!path) {
			errno = EBADF;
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
	if (kind != POSIX_FD_FILE) {
		memset(out, 0, sizeof(*out));
		out->st_mode = S_IFCHR | 0620;
		out->st_nlink = 1;
		out->st_blksize = 4096;
		return 0;
	}
	ret = ironos_fstat(handle, &kst);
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

int fstatat(int dirfd, const char *path, struct stat *out, int flags)
{
	char resolved[1024];

	(void)flags;
	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	return stat(resolved, out);
}

int mkdirat(int dirfd, const char *path, mode_t mode)
{
	char resolved[1024];

	if (posix_at_path(dirfd, path, resolved, sizeof(resolved)) < 0)
		return -1;
	return mkdir(resolved, mode);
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
