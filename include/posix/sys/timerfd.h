/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_TIMERFD_H
#define _POSIX_SYS_TIMERFD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <time.h>

#define TFD_CLOEXEC 02000000
#define TFD_NONBLOCK 04000
#define TFD_TIMER_ABSTIME 1

struct itimerspec {
	struct timespec it_interval;
	struct timespec it_value;
};

int timerfd_create(int clockid, int flags);
int timerfd_settime(int fd, int flags, const struct itimerspec *new_value,
		    struct itimerspec *old_value);
int timerfd_gettime(int fd, struct itimerspec *curr_value);

#ifdef __cplusplus
}
#endif

#endif