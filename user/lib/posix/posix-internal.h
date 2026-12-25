/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_POSIX_INTERNAL_H
#define _IRONOS_POSIX_INTERNAL_H

#include <ironos/native.h>
#include <errno.h>
#include <sys/types.h>

#define POSIX_KEYS 32
#define OPEN_MAX 64

enum posix_fd_kind {
	POSIX_FD_NONE = 0,
	POSIX_FD_CONSOLE_IN,
	POSIX_FD_CONSOLE_OUT,
	POSIX_FD_FILE,
	POSIX_FD_SOCKET,
	POSIX_FD_EPOLL,
	POSIX_FD_EVENTFD,
	POSIX_FD_DIR,
	POSIX_FD_TIMERFD,
};

void posix_fds_init(void);
int posix_fd_kind(int fd, long *handle);
int posix_fd_install(int start, int kind, long handle);
int posix_fd_assign(int fd, int kind, long handle);
void posix_fd_clear(int fd);

int posix_socket_release(long handle);
int posix_socket_addref(long handle);
int posix_socket_getflags(long handle);
int posix_socket_setflags(long handle, int flags);
long posix_socket_native(long handle);
long posix_socket_poll(long handle);
int posix_epoll_release(long handle);
int posix_epoll_addref(long handle);
int posix_eventfd_release(long handle);
int posix_eventfd_addref(long handle);
int posix_eventfd_getflags(long handle);
int posix_eventfd_setflags(long handle, int flags);
int posix_dir_alloc(const char *path);
int posix_dir_addref(long handle);
int posix_dir_release(long handle);
const char *posix_dir_path(long handle);
int posix_at_path(int dirfd, const char *path, char *out, size_t outsz);
long posix_timerfd_create(int clockid, int flags);
int posix_timerfd_addref(long handle);
int posix_timerfd_release(long handle);
int posix_timerfd_getflags(long handle);
int posix_timerfd_setflags(long handle, int flags);
int posix_timerfd_poll(long handle);
ssize_t posix_timerfd_read(long handle, void *buf, size_t count);
int posix_eventfd_revents(long handle, int events);
ssize_t posix_eventfd_read(long handle, void *buf, size_t count);
ssize_t posix_eventfd_write(long handle, const void *buf, size_t count);

struct posix_thread;

struct posix_tcb {
	void *self;
	int err;
	int pad;
	struct posix_thread *thread;
	void *keys[POSIX_KEYS];
};

static inline long posix_ret(long ret)
{
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return ret;
}

static inline void *posix_ptr(long ret)
{
	if (ret < 0) {
		errno = (int)(-ret);
		return 0;
	}
	return (void *)(uintptr_t)ret;
}

#endif
