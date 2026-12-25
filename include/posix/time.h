/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_TIME_H
#define _POSIX_TIME_H

#include <sys/types.h>

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_PROCESS_CPUTIME_ID 2
#define CLOCK_THREAD_CPUTIME_ID 3

struct timespec {
	time_t tv_sec;
	long tv_nsec;
};

int clock_gettime(int clock_id, struct timespec *tp);
int nanosleep(const struct timespec *req, struct timespec *rem);
time_t time(time_t *out);

#endif
