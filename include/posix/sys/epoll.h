/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_EPOLL_H
#define _POSIX_SYS_EPOLL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <signal.h>

typedef union epoll_data {
	void *ptr;
	int fd;
	unsigned int u32;
	unsigned long long u64;
} epoll_data_t;

struct epoll_event {
	unsigned int events;
	epoll_data_t data;
} __attribute__((packed));

#define EPOLLIN 0x001
#define EPOLLPRI 0x002
#define EPOLLOUT 0x004
#define EPOLLERR 0x008
#define EPOLLHUP 0x010
#define EPOLLRDNORM 0x040
#define EPOLLRDBAND 0x080
#define EPOLLWRNORM 0x100
#define EPOLLWRBAND 0x200
#define EPOLLMSG 0x400
#define EPOLLRDHUP 0x2000
#define EPOLLEXCLUSIVE (1u << 28)
#define EPOLLWAKEUP (1u << 29)
#define EPOLLONESHOT (1u << 30)
#define EPOLLET (1u << 31)

#define EPOLL_CTL_ADD 1
#define EPOLL_CTL_DEL 2
#define EPOLL_CTL_MOD 3

#define EPOLL_CLOEXEC 0x80000
#define EPOLL_NONBLOCK 0x800

typedef union epoll_data epoll_data_t;

int epoll_create(int size);
int epoll_create1(int flags);
int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event);
int epoll_wait(int epfd, struct epoll_event *events, int maxevents,
	       int timeout);
int epoll_pwait(int epfd, struct epoll_event *events, int maxevents,
		int timeout, const sigset_t *sigmask);

#ifdef __cplusplus
}
#endif

#endif
