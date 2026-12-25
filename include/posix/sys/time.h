/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_TIME_H
#define _POSIX_SYS_TIME_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

struct timeval {
	long tv_sec;
	long tv_usec;
};

int gettimeofday(struct timeval *tv, void *tz);

#ifdef __cplusplus
}
#endif

#endif
