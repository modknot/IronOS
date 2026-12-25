/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>

#define POSIX_TIMER_MAX 16

struct posix_timer {
	int used;
	int refs;
	int clockid;
	int nonblock;
	uint64_t deadline_ns;
	uint64_t interval_ns;
};

static struct posix_timer timers[POSIX_TIMER_MAX];

static struct posix_timer *timer_get(long handle)
{
	if (handle < 0 || handle >= POSIX_TIMER_MAX || !timers[handle].used)
		return 0;
	return &timers[handle];
}

static uint64_t clock_now_ns(int clockid)
{
	struct timespec ts;

	if (clock_gettime(clockid, &ts) < 0)
		return 0;
	return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int timespec_to_ns(const struct timespec *ts, uint64_t *out)
{
	if (!ts || ts->tv_sec < 0 || ts->tv_nsec < 0 ||
	    ts->tv_nsec >= 1000000000L)
		return -1;
	if ((uint64_t)ts->tv_sec > (~(uint64_t)0) / 1000000000ULL)
		return -1;
	*out = (uint64_t)ts->tv_sec * 1000000000ULL + (uint64_t)ts->tv_nsec;
	return 0;
}

long posix_timerfd_create(int clockid, int flags)
{
	int i;

	if (clockid != CLOCK_REALTIME && clockid != CLOCK_MONOTONIC)
		return -EINVAL;
	if (flags & ~(TFD_CLOEXEC | TFD_NONBLOCK))
		return -EINVAL;
	for (i = 0; i < POSIX_TIMER_MAX; i++) {
		if (!timers[i].used) {
			memset(&timers[i], 0, sizeof(timers[i]));
			timers[i].used = 1;
			timers[i].refs = 1;
			timers[i].clockid = clockid;
			timers[i].nonblock = (flags & TFD_NONBLOCK) != 0;
			return i;
		}
	}
	return -EMFILE;
}

int posix_timerfd_addref(long handle)
{
	struct posix_timer *t = timer_get(handle);

	if (!t)
		return -1;
	t->refs++;
	return 0;
}

int posix_timerfd_release(long handle)
{
	struct posix_timer *t = timer_get(handle);

	if (!t)
		return 0;
	if (--t->refs <= 0)
		memset(t, 0, sizeof(*t));
	return 0;
}

int posix_timerfd_getflags(long handle)
{
	struct posix_timer *t = timer_get(handle);

	if (!t)
		return 0;
	return t->nonblock ? O_NONBLOCK : 0;
}

int posix_timerfd_setflags(long handle, int flags)
{
	struct posix_timer *t = timer_get(handle);

	if (!t)
		return -1;
	t->nonblock = (flags & O_NONBLOCK) != 0;
	return 0;
}

static int timer_expired(struct posix_timer *t, uint64_t now)
{
	return t->deadline_ns && now >= t->deadline_ns;
}

int posix_timerfd_poll(long handle)
{
	struct posix_timer *t = timer_get(handle);

	if (!t)
		return -1;
	return timer_expired(t, clock_now_ns(t->clockid)) ? 1 : 0;
}

static void timer_consume(struct posix_timer *t, uint64_t now, uint64_t *count)
{
	if (!timer_expired(t, now)) {
		*count = 0;
		return;
	}
	if (!t->interval_ns) {
		*count = 1;
		t->deadline_ns = 0;
		return;
	}
	*count = 1 + (now - t->deadline_ns) / t->interval_ns;
	t->deadline_ns += *count * t->interval_ns;
}

ssize_t posix_timerfd_read(long handle, void *buf, size_t count)
{
	struct posix_timer *t = timer_get(handle);
	uint64_t expirations = 0;

	if (!t) {
		errno = EBADF;
		return -1;
	}
	if (!buf || count < sizeof(expirations)) {
		errno = EINVAL;
		return -1;
	}
	for (;;) {
		uint64_t now = clock_now_ns(t->clockid);

		timer_consume(t, now, &expirations);
		if (expirations)
			break;
		if (t->nonblock) {
			errno = EAGAIN;
			return -1;
		}
		{
			struct timespec req = { 0, 2000000L };

			(void)nanosleep(&req, 0);
		}
	}
	memcpy(buf, &expirations, sizeof(expirations));
	return (ssize_t)sizeof(expirations);
}

static void timer_remaining(struct posix_timer *t, struct timespec *out)
{
	uint64_t now = clock_now_ns(t->clockid);
	uint64_t left = 0;

	if (t->deadline_ns && t->deadline_ns > now)
		left = t->deadline_ns - now;
	out->tv_sec = (time_t)(left / 1000000000ULL);
	out->tv_nsec = (long)(left % 1000000000ULL);
}

int timerfd_create(int clockid, int flags)
{
	long ret = posix_timerfd_create(clockid, flags);
	int fd;

	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	fd = posix_fd_install(3, POSIX_FD_TIMERFD, ret);
	if (fd < 0) {
		(void)posix_timerfd_release(ret);
		errno = EMFILE;
		return -1;
	}
	return fd;
}

int timerfd_settime(int fd, int flags, const struct itimerspec *new_value,
		    struct itimerspec *old_value)
{
	long handle = 0;
	struct posix_timer *t;
	uint64_t value = 0;
	uint64_t interval = 0;
	uint64_t now;
	struct timespec old_rem;

	if (posix_fd_kind(fd, &handle) != POSIX_FD_TIMERFD)
		return (errno = EBADF, -1);
	t = timer_get(handle);
	if (!t)
		return (errno = EBADF, -1);
	if (!new_value || (flags & ~TFD_TIMER_ABSTIME))
		return (errno = EINVAL, -1);
	if (timespec_to_ns(&new_value->it_value, &value) < 0 ||
	    timespec_to_ns(&new_value->it_interval, &interval) < 0)
		return (errno = EINVAL, -1);
	if (old_value) {
		memset(old_value, 0, sizeof(*old_value));
		timer_remaining(t, &old_rem);
		old_value->it_value = old_rem;
		old_value->it_interval.tv_sec =
			(time_t)(t->interval_ns / 1000000000ULL);
		old_value->it_interval.tv_nsec =
			(long)(t->interval_ns % 1000000000ULL);
	}
	now = clock_now_ns(t->clockid);
	t->interval_ns = interval;
	if (!value) {
		t->deadline_ns = 0;
	} else if (flags & TFD_TIMER_ABSTIME) {
		t->deadline_ns = value;
	} else {
		t->deadline_ns = now + value;
		if (t->deadline_ns < now)
			t->deadline_ns = ~(uint64_t)0;
	}
	return 0;
}

int timerfd_gettime(int fd, struct itimerspec *curr_value)
{
	long handle = 0;
	struct posix_timer *t;

	if (posix_fd_kind(fd, &handle) != POSIX_FD_TIMERFD)
		return (errno = EBADF, -1);
	t = timer_get(handle);
	if (!t)
		return (errno = EBADF, -1);
	if (!curr_value)
		return (errno = EFAULT, -1);
	memset(curr_value, 0, sizeof(*curr_value));
	timer_remaining(t, &curr_value->it_value);
	curr_value->it_interval.tv_sec =
		(time_t)(t->interval_ns / 1000000000ULL);
	curr_value->it_interval.tv_nsec =
		(long)(t->interval_ns % 1000000000ULL);
	return 0;
}