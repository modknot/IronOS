/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_TIME_H
#define _POSIX_TIME_H

#ifdef __cplusplus
extern "C" {
#endif

#include <sys/types.h>
#include <stddef.h>
#include <locale.h>

typedef int clockid_t;

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_PROCESS_CPUTIME_ID 2
#define CLOCK_THREAD_CPUTIME_ID 3

struct timespec {
	time_t tv_sec;
	long tv_nsec;
};

struct tm {
	int tm_sec;
	int tm_min;
	int tm_hour;
	int tm_mday;
	int tm_mon;
	int tm_year;
	int tm_wday;
	int tm_yday;
	int tm_isdst;
	long tm_gmtoff;
	const char *tm_zone;
};

#define CLOCKS_PER_SEC 1000000L

int clock_gettime(int clock_id, struct timespec *tp);
#define TIMER_ABSTIME 1
int nanosleep(const struct timespec *req, struct timespec *rem);
int clock_nanosleep(clockid_t clock_id, int flags,
		    const struct timespec *req, struct timespec *rem);
time_t time(time_t *out);
clock_t clock(void);
double difftime(time_t end, time_t start);
int clock_getres(int clock_id, struct timespec *res);
struct tm *gmtime(const time_t *timer);
struct tm *gmtime_r(const time_t *timer, struct tm *out);
struct tm *localtime(const time_t *timer);
struct tm *localtime_r(const time_t *timer, struct tm *out);
time_t mktime(struct tm *tm);
size_t strftime(char *buf, size_t max, const char *fmt,
		const struct tm *tm);
size_t strftime_l(char *buf, size_t max, const char *fmt,
		  const struct tm *tm, locale_t loc);

#ifdef __cplusplus
}
#endif

#endif
