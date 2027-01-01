/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_LOCALE_H
#define _IRONOS_IO_LOCALE_H

#include <ironos/io/time.h>
#include <ironos/io/types.h>

#define IO_DATE_SHORT_YMDSLASH	0	/* 2027/1/1 */
#define IO_DATE_SHORT_ISO	1	/* 2027-01-01 */
#define IO_DATE_SHORT_MDY	2	/* 1/1/2027 */
#define IO_DATE_SHORT_DMY	3	/* 01/01/2027 */
#define IO_DATE_SHORT_CN	4	/* 2027年1月1日 */
#define IO_DATE_SHORT_COUNT	5

#define IO_DATE_LONG_CN		0	/* 2027年1月1日 */
#define IO_DATE_LONG_EN		1	/* January 1, 2027 */
#define IO_DATE_LONG_ISO	2	/* 2027-01-01 */
#define IO_DATE_LONG_DMY	3	/* 1 January 2027 */
#define IO_DATE_LONG_COUNT	4

#define IO_TIME_SHORT_HM		0	/* 14:18 */
#define IO_TIME_SHORT_HHMM	1	/* 14:18 with leading zero */
#define IO_TIME_SHORT_12H	2	/* 2:18 PM */
#define IO_TIME_SHORT_COUNT	3

#define IO_TIME_LONG_HMS		0	/* 14:18:38 */
#define IO_TIME_LONG_HHMMSS	1	/* 14:18:38 with leading zero */
#define IO_TIME_LONG_12H	2	/* 2:18:38 PM */
#define IO_TIME_LONG_COUNT	3

#define IO_FIRSTDAY_SUNDAY	0
#define IO_FIRSTDAY_MONDAY	1

#define IO_EXTRA_CAL_NONE	0
#define IO_EXTRA_CAL_LUNAR	1
#define IO_EXTRA_CAL_UTC		2

struct io_locale_state {
	int timezone;
	int dst_auto;
	int date_short;
	int date_long;
	int time_short;
	int time_long;
	int first_day;
	int extra_calendar;
};

const struct io_timezone *io_locale_timezone_at(int index);
const struct io_region *io_locale_region_at(int index);
int io_locale_region_tz(int region_index);
int io_locale_find_region_code(const char *code);
int io_locale_find_timezone_id(const char *id);
int io_locale_tz_offset_at(int tz_index, int dst_auto, long utc_unix);
int io_locale_tz_std_offset(int tz_index);
void io_locale_tz_label(int tz_index, int zh, char *buf, size_t n);
void io_locale_region_label(int region_index, int zh, char *buf, size_t n);
void io_locale_configure(const struct io_locale_state *st);
const struct io_locale_state *io_locale_current(void);
int io_locale_local_rtc(struct io_rtc *out);
long io_locale_local_unix(void);
long io_locale_local_to_utc(const struct io_rtc *local);
void io_locale_format_short_date(const struct io_rtc *t, char *buf, size_t n);
void io_locale_format_long_date(const struct io_rtc *t, char *buf, size_t n);
void io_locale_format_short_time(const struct io_rtc *t, char *buf, size_t n);
void io_locale_format_long_time(const struct io_rtc *t, char *buf, size_t n);
void io_locale_format_lunar(const struct io_rtc *t, char *buf, size_t n);
void io_locale_format_utc(const struct io_rtc *t, char *buf, size_t n);
int io_locale_weekday(const struct io_rtc *t);
void io_locale_unix_to_local(long utc_unix, struct io_rtc *out);
const char *io_locale_month_name(int month, int zh);
const char *io_locale_day_name(int weekday, int zh);

#endif
