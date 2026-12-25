/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static long long floor_div(long long a, long long b)
{
	long long q = a / b;

	if ((a % b) && ((a < 0) != (b < 0)))
		q--;
	return q;
}

static long long days_from_civil(int y, int m, int d)
{
	long long era;
	long long yoe;
	long long doy;
	long long doe;

	y -= m <= 2;
	era = floor_div(y, 400);
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

static struct tm *time_to_tm(time_t timer, struct tm *out)
{
	long long t = (long long)timer;
	long long days = floor_div(t, 86400);
	long long rem = t - days * 86400;
	long long z = days + 719468;
	long long era = floor_div(z, 146097);
	long long doe = z - era * 146097;
	long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	long long y = yoe + era * 400;
	long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	long long mp = (5 * doy + 2) / 153;
	long long d = doy - (153 * mp + 2) / 5 + 1;
	long long m = mp + (mp < 10 ? 3 : -9);
	static const int mdays[12] = {
		31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
	};
	int year;
	int mon;
	int leap;
	int yday = 0;

	y += m <= 2;
	year = (int)y;
	mon = (int)m;
	if (!out)
		return 0;
	out->tm_sec = (int)(rem % 60);
	out->tm_min = (int)((rem / 60) % 60);
	out->tm_hour = (int)(rem / 3600);
	out->tm_mday = (int)d;
	out->tm_mon = mon - 1;
	out->tm_year = year - 1900;
	out->tm_wday = (int)((days + 4) % 7 + ((days + 4) % 7 < 0 ? 7 : 0));
	leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
	for (int i = 0; i < mon - 1; i++) {
		yday += mdays[i];
		if (i == 1 && leap)
			yday++;
	}
	out->tm_yday = yday + (int)d - 1;
	out->tm_isdst = 0;
	out->tm_gmtoff = 0;
	out->tm_zone = "UTC";
	return out;
}

struct tm *gmtime_r(const time_t *timer, struct tm *out)
{
	if (!timer || !out)
		return 0;
	return time_to_tm(*timer, out);
}

struct tm *gmtime(const time_t *timer)
{
	static struct tm result;

	if (!timer)
		return 0;
	return time_to_tm(*timer, &result);
}

struct tm *localtime_r(const time_t *timer, struct tm *out)
{
	return gmtime_r(timer, out);
}

struct tm *localtime(const time_t *timer)
{
	return gmtime(timer);
}

time_t mktime(struct tm *tm)
{
	long long days;
	long long seconds;

	if (!tm) {
		errno = EINVAL;
		return -1;
	}
	days = days_from_civil(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
	seconds = days * 86400 + (long long)tm->tm_hour * 3600 +
		  (long long)tm->tm_min * 60 + tm->tm_sec;
	time_to_tm((time_t)seconds, tm);
	return (time_t)seconds;
}

double difftime(time_t end, time_t start)
{
	return (double)(end - start);
}

int clock_getres(int clock_id, struct timespec *res)
{
	if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC &&
	    clock_id != CLOCK_PROCESS_CPUTIME_ID &&
	    clock_id != CLOCK_THREAD_CPUTIME_ID) {
		errno = EINVAL;
		return -1;
	}
	if (res) {
		res->tv_sec = 0;
		res->tv_nsec = 1000000L;
	}
	return 0;
}

clock_t clock(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) < 0)
		return 0;
	return (clock_t)(ts.tv_sec * CLOCKS_PER_SEC + ts.tv_nsec / 1000);
}

static size_t str_append(char *buf, size_t max, size_t pos, const char *text)
{
	while (*text) {
		if (pos + 1 < max)
			buf[pos] = *text;
		pos++;
		text++;
	}
	return pos;
}

static size_t num_append(char *buf, size_t max, size_t pos, int value, int width,
			 char pad)
{
	char tmp[16];
	int n = 0;
	unsigned int v;

	if (value < 0) {
		if (pos + 1 < max)
			buf[pos] = '-';
		pos++;
		v = (unsigned int)(-value);
	} else {
		v = (unsigned int)value;
	}
	do {
		tmp[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (n < width)
		tmp[n++] = pad;
	for (int i = n - 1; i >= 0; i--) {
		if (pos + 1 < max)
			buf[pos] = tmp[i];
		pos++;
	}
	return pos;
}

static size_t append_fmt(char *buf, size_t max, size_t pos, const char *fmt,
			 const struct tm *tm)
{
	char sub[64];
	size_t n = strftime(sub, sizeof(sub), fmt, tm);

	for (size_t i = 0; i < n; i++) {
		if (pos + 1 < max)
			buf[pos] = sub[i];
		pos++;
	}
	return pos;
}

static const char *const short_days[7] = {
	"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};
static const char *const long_days[7] = {
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
	"Saturday"
};
static const char *const short_months[12] = {
	"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct",
	"Nov", "Dec"
};
static const char *const long_months[12] = {
	"January", "February", "March", "April", "May", "June", "July",
	"August", "September", "October", "November", "December"
};

size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm)
{
	size_t pos = 0;

	if (!buf || !fmt || !tm)
		return 0;
	for (const char *p = fmt; *p; p++) {
		char spec;
		char tmp[16];
		int val;

		if (*p != '%') {
			if (pos + 1 < max)
				buf[pos] = *p;
			pos++;
			continue;
		}
		p++;
		if (!*p)
			break;
		spec = *p;
		switch (spec) {
		case '%':
			if (pos + 1 < max)
				buf[pos] = '%';
			pos++;
			break;
		case 'n':
			if (pos + 1 < max)
				buf[pos] = '\n';
			pos++;
			break;
		case 't':
			if (pos + 1 < max)
				buf[pos] = '\t';
			pos++;
			break;
		case 'a':
			pos = str_append(buf, max, pos,
					 short_days[tm->tm_wday >= 0 && tm->tm_wday < 7 ?
						    tm->tm_wday : 0]);
			break;
		case 'A':
			pos = str_append(buf, max, pos,
					 long_days[tm->tm_wday >= 0 && tm->tm_wday < 7 ?
						   tm->tm_wday : 0]);
			break;
		case 'b':
		case 'h':
			pos = str_append(buf, max, pos,
					 short_months[tm->tm_mon >= 0 && tm->tm_mon < 12 ?
						      tm->tm_mon : 0]);
			break;
		case 'B':
			pos = str_append(buf, max, pos,
					 long_months[tm->tm_mon >= 0 && tm->tm_mon < 12 ?
						     tm->tm_mon : 0]);
			break;
		case 'C':
			pos = num_append(buf, max, pos, (tm->tm_year + 1900) / 100,
					 2, '0');
			break;
		case 'd':
			pos = num_append(buf, max, pos, tm->tm_mday, 2, '0');
			break;
		case 'e':
			pos = num_append(buf, max, pos, tm->tm_mday, 2, ' ');
			break;
		case 'D':
			pos = append_fmt(buf, max, pos, "%m/%d/%y", tm);
			break;
		case 'F':
			pos = append_fmt(buf, max, pos, "%Y-%m-%d", tm);
			break;
		case 'H':
			pos = num_append(buf, max, pos, tm->tm_hour, 2, '0');
			break;
		case 'I':
			val = tm->tm_hour % 12;
			pos = num_append(buf, max, pos, val ? val : 12, 2, '0');
			break;
		case 'j':
			pos = num_append(buf, max, pos, tm->tm_yday + 1, 3, '0');
			break;
		case 'm':
			pos = num_append(buf, max, pos, tm->tm_mon + 1, 2, '0');
			break;
		case 'M':
			pos = num_append(buf, max, pos, tm->tm_min, 2, '0');
			break;
		case 'p':
			pos = str_append(buf, max, pos, tm->tm_hour < 12 ? "AM" : "PM");
			break;
		case 'R':
			pos = append_fmt(buf, max, pos, "%H:%M", tm);
			break;
		case 'S':
			pos = num_append(buf, max, pos, tm->tm_sec, 2, '0');
			break;
		case 'T':
			pos = append_fmt(buf, max, pos, "%H:%M:%S", tm);
			break;
		case 'u':
			pos = num_append(buf, max, pos,
					 tm->tm_wday == 0 ? 7 : tm->tm_wday, 1, '0');
			break;
		case 'w':
			pos = num_append(buf, max, pos, tm->tm_wday, 1, '0');
			break;
		case 'x':
			pos = append_fmt(buf, max, pos, "%m/%d/%y", tm);
			break;
		case 'X':
			pos = append_fmt(buf, max, pos, "%H:%M:%S", tm);
			break;
		case 'y':
			pos = num_append(buf, max, pos, (tm->tm_year + 1900) % 100, 2, '0');
			break;
		case 'Y':
			pos = num_append(buf, max, pos, tm->tm_year + 1900, 4, '0');
			break;
		case 'z':
			pos = str_append(buf, max, pos, "+0000");
			break;
		case 'Z':
			pos = str_append(buf, max, pos, tm->tm_zone ? tm->tm_zone : "UTC");
			break;
		case 'c':
			pos = append_fmt(buf, max, pos, "%a %b %e %H:%M:%S %Y", tm);
			break;
		default:
			if (pos + 1 < max)
				buf[pos] = '%';
			pos++;
			if (pos + 1 < max)
				buf[pos] = spec;
			pos++;
			break;
		}
		(void)tmp;
	}
	if (max)
		buf[pos < max ? pos : max - 1] = '\0';
	return pos;
}

size_t strftime_l(char *buf, size_t max, const char *fmt,
		  const struct tm *tm, locale_t loc)
{
	(void)loc;
	return strftime(buf, max, fmt, tm);
}
