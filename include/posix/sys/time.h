/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_TIME_H
#define _POSIX_SYS_TIME_H

#include <stdint.h>

struct timeval {
	long tv_sec;
	long tv_usec;
};

int gettimeofday(struct timeval *tv, void *tz);

#endif
