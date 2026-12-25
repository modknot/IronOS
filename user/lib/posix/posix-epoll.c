/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/epoll.h>
#include <time.h>

#define EPOLL_MAX_INST 8
#define EPOLL_MAX_WATCH 32

struct epoll_watch {
	int fd;
	unsigned int events;
	epoll_data_t data;
	int active;
};

struct epoll_obj {
	int refs;
	volatile int lock;
	int used;
	int flags;
	struct epoll_watch watches[EPOLL_MAX_WATCH];
};

static struct epoll_obj epolls[EPOLL_MAX_INST];

static void ep_lock(struct epoll_obj *o)
{
	while (__atomic_test_and_set(&o->lock, __ATOMIC_ACQUIRE))
		(void)ironos_sleep(0);
}

static void ep_unlock(struct epoll_obj *o)
{
	__atomic_clear(&o->lock, __ATOMIC_RELEASE);
}

static struct epoll_obj *ep_get(long handle)
{
	if (handle < 0 || handle >= EPOLL_MAX_INST || !epolls[handle].refs)
		return 0;
	return &epolls[handle];
}

int epoll_create1(int flags)
{
	int idx = -1;
	int fd;

	for (int i = 0; i < EPOLL_MAX_INST; i++) {
		if (!epolls[i].refs) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {
		errno = EMFILE;
		return -1;
	}
	fd = posix_fd_install(3, POSIX_FD_EPOLL, idx);
	if (fd < 0) {
		errno = EMFILE;
		return -1;
	}
	memset(&epolls[idx], 0, sizeof(epolls[idx]));
	epolls[idx].refs = 1;
	epolls[idx].used = 1;
	epolls[idx].flags = flags;
	return fd;
}

int epoll_create(int size)
{
	if (size <= 0) {
		errno = EINVAL;
		return -1;
	}
	return epoll_create1(0);
}

int posix_epoll_addref(long handle)
{
	struct epoll_obj *o = ep_get(handle);

	if (!o)
		return -1;
	ep_lock(o);
	o->refs++;
	ep_unlock(o);
	return 0;
}

int posix_epoll_release(long handle)
{
	struct epoll_obj *o = ep_get(handle);

	if (!o)
		return -1;
	ep_lock(o);
	if (o->refs > 0)
		o->refs--;
	ep_unlock(o);
	return 0;
}

int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event)
{
	long handle = 0;
	struct epoll_obj *o;
	struct epoll_watch *w = 0;
	int free_slot = -1;

	if (posix_fd_kind(epfd, &handle) != POSIX_FD_EPOLL)
		return (errno = EBADF), -1;
	o = ep_get(handle);
	if (!o)
		return (errno = EBADF), -1;
	if (fd == epfd)
		return (errno = EINVAL), -1;
	if (op != EPOLL_CTL_DEL && !event)
		return (errno = EFAULT), -1;
	if (op != EPOLL_CTL_DEL && posix_fd_kind(fd, 0) == POSIX_FD_NONE)
		return (errno = EBADF), -1;
	ep_lock(o);
	for (int i = 0; i < EPOLL_MAX_WATCH; i++) {
		if (o->watches[i].active && o->watches[i].fd == fd) {
			w = &o->watches[i];
			break;
		}
		if (!o->watches[i].active && free_slot < 0)
			free_slot = i;
	}
	if (op == EPOLL_CTL_ADD) {
		if (w) {
			ep_unlock(o);
			return (errno = EEXIST), -1;
		}
		if (free_slot < 0) {
			ep_unlock(o);
			return (errno = ENOMEM), -1;
		}
		w = &o->watches[free_slot];
		w->fd = fd;
		w->events = event->events;
		w->data = event->data;
		w->active = 1;
		ep_unlock(o);
		return 0;
	}
	if (!w) {
		ep_unlock(o);
		return (errno = ENOENT), -1;
	}
	if (op == EPOLL_CTL_DEL) {
		w->active = 0;
		ep_unlock(o);
		return 0;
	}
	if (op == EPOLL_CTL_MOD) {
		w->events = event->events;
		w->data = event->data;
		ep_unlock(o);
		return 0;
	}
	ep_unlock(o);
	return (errno = EINVAL), -1;
}

static int elapsed_ms_ep(const struct timespec *start)
{
	struct timespec now;

	if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
		return 0;
	return (int)((now.tv_sec - start->tv_sec) * 1000 +
		     (now.tv_nsec - start->tv_nsec) / 1000000);
}

int epoll_pwait(int epfd, struct epoll_event *events, int maxevents,
		int timeout, const sigset_t *sigmask)
{
	long handle = 0;
	struct epoll_obj *o;
	struct pollfd pfds[EPOLL_MAX_WATCH];
	int map[EPOLL_MAX_WATCH];
	unsigned int masks[EPOLL_MAX_WATCH];
	epoll_data_t datas[EPOLL_MAX_WATCH];
	struct timespec start;
	int infinite = timeout < 0;

	(void)sigmask;
	if (posix_fd_kind(epfd, &handle) != POSIX_FD_EPOLL)
		return (errno = EBADF), -1;
	o = ep_get(handle);
	if (!o)
		return (errno = EBADF), -1;
	if (!events || maxevents <= 0)
		return (errno = EINVAL), -1;
	(void)clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		int n = 0;
		int ready;
		int out = 0;
		int remain = timeout;

		ep_lock(o);
		for (int i = 0; i < EPOLL_MAX_WATCH; i++) {
			struct epoll_watch *w = &o->watches[i];

			if (!w->active)
				continue;
			if (posix_fd_kind(w->fd, 0) == POSIX_FD_NONE) {
				w->active = 0;
				continue;
			}
			pfds[n].fd = w->fd;
			pfds[n].events = 0;
			if (w->events & (EPOLLIN | EPOLLRDNORM))
				pfds[n].events |= POLLIN | POLLRDNORM;
			if (w->events & EPOLLOUT)
				pfds[n].events |= POLLOUT;
			if (w->events & EPOLLPRI)
				pfds[n].events |= POLLPRI;
			pfds[n].revents = 0;
			map[n] = i;
			masks[n] = w->events;
			datas[n] = w->data;
			n++;
		}
		ep_unlock(o);
		if (!infinite) {
			remain = timeout - elapsed_ms_ep(&start);
			if (remain < 0)
				remain = 0;
		}
		ready = n ? poll(pfds, (nfds_t)n, remain) : 0;
		if (ready < 0)
			return -1;
		for (int i = 0; i < n && out < maxevents; i++) {
			unsigned int rev = 0;

			if (!pfds[i].revents)
				continue;
			if (pfds[i].revents & (POLLIN | POLLRDNORM))
				rev |= EPOLLIN | EPOLLRDNORM;
			if (pfds[i].revents & POLLOUT)
				rev |= EPOLLOUT;
			if (pfds[i].revents & POLLPRI)
				rev |= EPOLLPRI;
			if (pfds[i].revents & POLLERR)
				rev |= EPOLLERR;
			if (pfds[i].revents & POLLHUP)
				rev |= EPOLLHUP;
			if (pfds[i].revents & POLLNVAL)
				rev |= EPOLLERR;
			events[out].events = rev | (masks[i] & (EPOLLERR | EPOLLHUP));
			events[out].data = datas[i];
			out++;
			if (masks[i] & EPOLLONESHOT) {
				ep_lock(o);
				o->watches[map[i]].events = 0;
				ep_unlock(o);
			}
		}
		if (out > 0)
			return out;
		if (ready == 0) {
			if (infinite)
				continue;
			if (timeout == 0 || elapsed_ms_ep(&start) >= timeout)
				return 0;
		}
		if (!infinite && elapsed_ms_ep(&start) >= timeout)
			return 0;
	}
}

int epoll_wait(int epfd, struct epoll_event *events, int maxevents,
	       int timeout)
{
	return epoll_pwait(epfd, events, maxevents, timeout, 0);
}
