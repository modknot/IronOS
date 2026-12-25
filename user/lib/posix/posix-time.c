/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <time.h>
#include <sys/time.h>
#include <sched.h>

int clock_gettime(int clock_id, struct timespec *tp)
{
	struct ironos_timespec kt;
	long ret;

	if (!tp) {
		errno = EFAULT;
		return -1;
	}
	if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
		errno = EINVAL;
		return -1;
	}
	ret = ironos_clock_gettime(clock_id, &kt);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	tp->tv_sec = (time_t)kt.tv_sec;
	tp->tv_nsec = (long)kt.tv_nsec;
	return 0;
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
	uint64_t ms;

	if (!req || req->tv_sec < 0 || req->tv_nsec < 0 ||
	    req->tv_nsec >= 1000000000L) {
		errno = EINVAL;
		return -1;
	}
	if ((uint64_t)req->tv_sec > (~(uint64_t)0) / 1000 - 1) {
		errno = EINVAL;
		return -1;
	}
	ms = (uint64_t)req->tv_sec * 1000UL +
	     ((uint64_t)req->tv_nsec + 999999UL) / 1000000UL;
	if (ms) {
		unsigned long left = (unsigned long)ms;

		while (left) {
			unsigned long chunk = left > 1000UL ? 1000UL : left;

			ironos_sleep(chunk);
			left -= chunk;
		}
	}
	if (rem) {
		rem->tv_sec = 0;
		rem->tv_nsec = 0;
	}
	return 0;
}

int clock_nanosleep(clockid_t clock_id, int flags,
		    const struct timespec *req, struct timespec *rem)
{
	if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC)
		return EINVAL;
	if (!req || req->tv_sec < 0 || req->tv_nsec < 0 ||
	    req->tv_nsec >= 1000000000L || (flags & ~TIMER_ABSTIME))
		return EINVAL;
	if (!(flags & TIMER_ABSTIME)) {
		if (nanosleep(req, rem) < 0)
			return errno;
		return 0;
	}
	for (;;) {
		struct timespec now, left;

		if (clock_gettime(clock_id, &now) < 0)
			return errno;
		if (req->tv_sec < now.tv_sec ||
		    (req->tv_sec == now.tv_sec &&
		     req->tv_nsec <= now.tv_nsec))
			return 0;
		left.tv_sec = req->tv_sec - now.tv_sec;
		left.tv_nsec = req->tv_nsec - now.tv_nsec;
		if (left.tv_nsec < 0) {
			left.tv_sec--;
			left.tv_nsec += 1000000000L;
		}
		if (nanosleep(&left, 0) < 0)
			return errno;
	}
}

time_t time(time_t *out)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_REALTIME, &ts) < 0)
		return (time_t)-1;
	if (out)
		*out = ts.tv_sec;
	return ts.tv_sec;
}

int sched_yield(void)
{
	ironos_sleep(0);
	return 0;
}

int gettimeofday(struct timeval *tv, void *tz)
{
	struct timespec ts;

	(void)tz;
	if (!tv) {
		errno = EFAULT;
		return -1;
	}
	if (clock_gettime(CLOCK_REALTIME, &ts) < 0)
		return -1;
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / 1000;
	return 0;
}
