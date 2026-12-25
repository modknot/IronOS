/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int elapsed_ms(const struct timespec *start)
{
	struct timespec now;

	if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
		return 0;
	return (int)((now.tv_sec - start->tv_sec) * 1000 +
		     (now.tv_nsec - start->tv_nsec) / 1000000);
}

static int socket_revents(int fd, short events)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);
	int revents = 0;

	if (kind == POSIX_FD_NONE)
		return POLLNVAL;
	if (kind == POSIX_FD_SOCKET) {
		long ev = posix_socket_poll(handle);

		if (ev < 0) {
			revents |= POLLERR;
			return revents;
		}
		if ((events & (POLLIN | POLLRDNORM)) && (ev & 1))
			revents |= POLLIN;
		if ((events & (POLLOUT | POLLWRNORM)) && (ev & 2))
			revents |= POLLOUT;
		if (ev & 4)
			revents |= POLLERR | POLLHUP;
		return revents;
	}
	if (kind == POSIX_FD_EVENTFD)
		return posix_eventfd_revents(handle, events);
	if (kind == POSIX_FD_TIMERFD) {
		long ev = posix_timerfd_poll(handle);

		if (ev < 0)
			return POLLERR;
		if (ev && (events & (POLLIN | POLLRDNORM)))
			revents |= POLLIN;
		return revents;
	}
	if (kind == POSIX_FD_FILE) {
		long ev = ironos_file_poll(handle);

		if (ev < 0)
			return POLLERR;
		if ((events & (POLLIN | POLLRDNORM)) && (ev & 1))
			revents |= POLLIN;
		if ((events & (POLLOUT | POLLWRNORM)) && (ev & 2))
			revents |= POLLOUT;
		if (ev & 4)
			revents |= POLLHUP;
		return revents;
	}
	if (kind == POSIX_FD_EPOLL) {
		if (events & POLLIN)
			revents |= POLLIN;
		return revents;
	}
	/* Regular files and consoles are always ready. */
	if (events & (POLLIN | POLLRDNORM))
		revents |= POLLIN;
	if (events & (POLLOUT | POLLWRNORM))
		revents |= POLLOUT;
	return revents;
}

int poll(struct pollfd *fds, nfds_t count, int timeout_ms)
{
	struct timespec start;
	int infinite = timeout_ms < 0;
	nfds_t i;

	if (!fds && count) {
		errno = EFAULT;
		return -1;
	}
	(void)clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		int ready = 0;

		for (i = 0; i < count; i++) {
			fds[i].revents = 0;
			if (fds[i].fd < 0)
				continue;
			fds[i].revents = (short)socket_revents(fds[i].fd,
							       fds[i].events);
			if (fds[i].revents)
				ready++;
		}
		if (ready || timeout_ms == 0)
			return ready;
		if (!infinite && elapsed_ms(&start) >= timeout_ms)
			return 0;
		{
			struct timespec req = { 0, 2000000L };

			(void)nanosleep(&req, 0);
		}
	}
}

int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
	   struct timeval *timeout)
{
	struct pollfd pfds[FD_SETSIZE];
	int map[FD_SETSIZE];
	int n = 0;
	int timeout_ms = -1;
	int ret;
	int fd;

	if (nfds < 0 || nfds > FD_SETSIZE) {
		errno = EINVAL;
		return -1;
	}
	if (timeout) {
		long long ms = (long long)timeout->tv_sec * 1000 +
			       (timeout->tv_usec + 999) / 1000;

		if (ms < 0)
			ms = 0;
		if (ms > 2147483647LL)
			ms = 2147483647LL;
		timeout_ms = (int)ms;
	}
	for (fd = 0; fd < nfds; fd++) {
		short events = 0;

		if (readfds && FD_ISSET(fd, readfds))
			events |= POLLIN;
		if (writefds && FD_ISSET(fd, writefds))
			events |= POLLOUT;
		if (exceptfds && FD_ISSET(fd, exceptfds))
			events |= POLLPRI;
		if (!events)
			continue;
		pfds[n].fd = fd;
		pfds[n].events = events;
		pfds[n].revents = 0;
		map[n] = fd;
		n++;
	}
	ret = poll(pfds, (nfds_t)n, timeout_ms);
	if (ret < 0)
		return -1;
	if (readfds)
		FD_ZERO(readfds);
	if (writefds)
		FD_ZERO(writefds);
	if (exceptfds)
		FD_ZERO(exceptfds);
	for (int i = 0; i < n; i++) {
		if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
			if (readfds)
				FD_SET(map[i], readfds);
		}
		if (pfds[i].revents & POLLOUT) {
			if (writefds)
				FD_SET(map[i], writefds);
		}
		if (pfds[i].revents & (POLLERR | POLLHUP)) {
			if (exceptfds)
				FD_SET(map[i], exceptfds);
		}
	}
	return ret;
}
