// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>

static struct io_locale_state cur = {
	.timezone = 0,
	.dst_auto = 1,
	.date_short = IO_DATE_SHORT_YMDSLASH,
	.date_long = IO_DATE_LONG_CN,
	.time_short = IO_TIME_SHORT_HM,
	.time_long = IO_TIME_LONG_HMS,
	.first_day = IO_FIRSTDAY_MONDAY,
	.extra_calendar = IO_EXTRA_CAL_NONE,
};

static const char *const months_zh[] = {
	"1月", "2月", "3月", "4月", "5月", "6月",
	"7月", "8月", "9月", "10月", "11月", "12月"
};
static const char *const months_en[] = {
	"January", "February", "March", "April", "May", "June",
	"July", "August", "September", "October", "November", "December"
};
static const char *const days_en[] = {
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};
static const char *const days_zh[] = {
	"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"
};

static int is_leap(int y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static int days_in_month(int y, int m)
{
	static const u8 d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (m < 1 || m > 12)
		return 30;
	if (m == 2 && is_leap(y))
		return 29;
	return d[m - 1];
}

static long io_locale_days_from_civil(int y, int m, int d)
{
	y -= m <= 2;
	int era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return (long)era * 146097 + (long)doe - 719468;
}

static void civil_from_days(long z, int *y, int *m, int *d)
{
	z += 719468;
	long era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	long yy = (long)yoe + era * 400;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	unsigned dd = doy - (153 * mp + 2) / 5 + 1;
	unsigned mm = mp + (mp < 10 ? 3 : -9);

	yy += mm <= 2;
	if (y)
		*y = (int)yy;
	if (m)
		*m = (int)mm;
	if (d)
		*d = (int)dd;
}

static long rtc_to_unix(const struct io_rtc *t)
{
	long days = io_locale_days_from_civil(t->year, t->month, t->day);

	return days * 86400L + (long)t->hour * 3600L +
	       (long)t->min * 60L + t->sec;
}

static void unix_to_rtc(long unix, struct io_rtc *t)
{
	long days = unix / 86400;
	long rem = unix % 86400;

	if (rem < 0) {
		rem += 86400;
		days--;
	}
	int y, m, d;

	civil_from_days(days, &y, &m, &d);
	t->year = (u16)y;
	t->month = (u8)m;
	t->day = (u8)d;
	t->hour = (u8)(rem / 3600);
	t->min = (u8)((rem % 3600) / 60);
	t->sec = (u8)(rem % 60);
}

static int weekday_of(int y, int m, int d)
{
	long days = io_locale_days_from_civil(y, m, d);

	return (int)((days + 4) % 7 + 7) % 7;
}

const struct io_timezone *io_locale_timezone_at(int index)
{
	if (index < 0 || index >= io_timezone_count)
		return 0;
	return &io_timezones[index];
}

const struct io_region *io_locale_region_at(int index)
{
	if (index < 0 || index >= io_region_count)
		return 0;
	return &io_regions[index];
}

int io_locale_region_tz(int region_index)
{
	const struct io_region *r = io_locale_region_at(region_index);

	if (!r)
		return 0;
	return (int)r->tz_index;
}

int io_locale_find_region_code(const char *code)
{
	int i;

	if (!code)
		return -1;
	for (i = 0; i < io_region_count; i++) {
		if (strcmp(io_regions[i].code, code) == 0)
			return i;
	}
	return -1;
}

int io_locale_find_timezone_id(const char *id)
{
	int i;

	if (!id)
		return -1;
	for (i = 0; i < io_timezone_count; i++) {
		if (strcmp(io_timezones[i].id, id) == 0)
			return i;
	}
	return -1;
}

int io_locale_tz_std_offset(int tz_index)
{
	const struct io_timezone *z = io_locale_timezone_at(tz_index);

	return z ? (int)z->std_offset : 0;
}

static int last_weekday(int y, int m, int wday)
{
	int d = days_in_month(y, m);

	while (weekday_of(y, m, d) != wday)
		d--;
	return d;
}

static int nth_weekday(int y, int m, int wday, int nth)
{
	int d = 1;
	int cnt = 0;

	while (d <= days_in_month(y, m)) {
		if (weekday_of(y, m, d) == wday) {
			cnt++;
			if (cnt == nth)
				return d;
		}
		d++;
	}
	return d;
}

static long transition_utc(int y, int m, int d, int hour, int offset_min)
{
	long local = io_locale_days_from_civil(y, m, d) * 86400L +
		     (long)hour * 3600L;

	return local - (long)offset_min * 60L;
}

static long dst_start_utc(const struct io_timezone *z, int y, int local_hour)
{
	int std = z->std_offset;

	switch (z->dst_rule) {
	case 1: /* US/Canada: 2nd Sunday March 02:00 local */
		return transition_utc(y, 3, nth_weekday(y, 3, 0, 2), local_hour, std);
	case 2: /* EU: last Sunday March 01:00 UTC */
		return transition_utc(y, 3, last_weekday(y, 3, 0), 1, 0);
	case 3: /* Australia: first Sunday October 02:00 local */
		return transition_utc(y, 10, nth_weekday(y, 10, 0, 1), local_hour, std);
	case 4: /* New Zealand: last Sunday September 02:00 local */
		return transition_utc(y, 9, last_weekday(y, 9, 0), local_hour, std);
	case 5: /* Chile: first Sunday September 00:00 local */
		return transition_utc(y, 9, nth_weekday(y, 9, 0, 1), local_hour, std);
	default:
		return 0;
	}
}

static long dst_end_utc(const struct io_timezone *z, int y, int local_hour)
{
	int std = z->std_offset;
	int daylight = std + 60;

	switch (z->dst_rule) {
	case 1: /* US/Canada: 1st Sunday November 02:00 local daylight */
		return transition_utc(y, 11, nth_weekday(y, 11, 0, 1), local_hour, daylight);
	case 2: /* EU: last Sunday October 01:00 UTC */
		return transition_utc(y, 10, last_weekday(y, 10, 0), 1, 0);
	case 3: /* Australia: first Sunday April 03:00 local daylight */
		return transition_utc(y, 4, nth_weekday(y, 4, 0, 1), local_hour, daylight);
	case 4: /* New Zealand: first Sunday April 03:00 local daylight */
		return transition_utc(y, 4, nth_weekday(y, 4, 0, 1), local_hour, daylight);
	case 5: /* Chile: first Sunday April 00:00 local daylight */
		return transition_utc(y, 4, nth_weekday(y, 4, 0, 1), local_hour, daylight);
	default:
		return 0;
	}
}

int io_locale_tz_offset_at(int tz_index, int dst_auto, long utc_unix)
{
	const struct io_timezone *z = io_locale_timezone_at(tz_index);
	int y, m, d;

	if (!z)
		return 0;
	if (!dst_auto || z->dst_rule == 0)
		return z->std_offset;

	/* Determine UTC year around the timestamp. */
	{
		struct io_rtc rt;

		unix_to_rtc(utc_unix, &rt);
		y = rt.year;
	}
	(void)m;
	(void)d;
	if (z->dst_rule == 3 || z->dst_rule == 4 || z->dst_rule == 5) {
		long start = dst_start_utc(z, y - 1, z->dst_rule == 3 || z->dst_rule == 4 ? 2 : 0);
		long end = dst_end_utc(z, y, z->dst_rule == 3 || z->dst_rule == 4 ? 3 : 0);

		if (utc_unix >= start && utc_unix < end)
			return z->std_offset + 60;
		return z->std_offset;
	}
	{
		long start = dst_start_utc(z, y, 2);
		long end = dst_end_utc(z, y, 2);

		if (utc_unix >= start && utc_unix < end)
			return z->std_offset + 60;
	}
	return z->std_offset;
}

void io_locale_tz_label(int tz_index, int zh, char *buf, size_t n)
{
	const struct io_timezone *z = io_locale_timezone_at(tz_index);
	int off;
	const char *sign;
	int a;

	if (!z) {
		snprintf(buf, n, "UTC");
		return;
	}
	off = z->std_offset;
	sign = off < 0 ? "-" : "+";
	a = off < 0 ? -off : off;
	snprintf(buf, n, "(UTC%s%02d:%02d) %s", sign, a / 60, a % 60,
		 zh ? z->name_zh : z->name_en);
}

void io_locale_region_label(int region_index, int zh, char *buf, size_t n)
{
	const struct io_region *r = io_locale_region_at(region_index);

	if (!r) {
		snprintf(buf, n, "%s", zh ? "未知" : "Unknown");
		return;
	}
	snprintf(buf, n, "%s", zh ? r->name_zh : r->name_en);
}

void io_locale_configure(const struct io_locale_state *st)
{
	if (!st)
		return;
	cur = *st;
	if (cur.timezone < 0 || cur.timezone >= io_timezone_count)
		cur.timezone = 0;
	if (cur.date_short < 0 || cur.date_short >= IO_DATE_SHORT_COUNT)
		cur.date_short = IO_DATE_SHORT_YMDSLASH;
	if (cur.date_long < 0 || cur.date_long >= IO_DATE_LONG_COUNT)
		cur.date_long = IO_DATE_LONG_CN;
	if (cur.time_short < 0 || cur.time_short >= IO_TIME_SHORT_COUNT)
		cur.time_short = IO_TIME_SHORT_HM;
	if (cur.time_long < 0 || cur.time_long >= IO_TIME_LONG_COUNT)
		cur.time_long = IO_TIME_LONG_HMS;
	if (cur.first_day < 0 || cur.first_day > 1)
		cur.first_day = IO_FIRSTDAY_MONDAY;
	if (cur.extra_calendar < 0 || cur.extra_calendar > 2)
		cur.extra_calendar = IO_EXTRA_CAL_NONE;
}

const struct io_locale_state *io_locale_current(void)
{
	return &cur;
}

int io_locale_local_rtc(struct io_rtc *out)
{
	struct io_rtc utc;
	long unix_utc;

	if (!out || io_rtc_read(&utc) < 0)
		return -1;
	unix_utc = rtc_to_unix(&utc);
	unix_to_rtc(unix_utc + (long)io_locale_tz_offset_at(cur.timezone, cur.dst_auto, unix_utc) * 60L, out);
	return 0;
}

long io_locale_local_unix(void)
{
	struct io_rtc utc;
	long unix_utc;

	if (io_rtc_read(&utc) < 0)
		return 0;
	unix_utc = rtc_to_unix(&utc);
	return unix_utc + (long)io_locale_tz_offset_at(cur.timezone, cur.dst_auto, unix_utc) * 60L;
}

long io_locale_local_to_utc(const struct io_rtc *local)
{
	long local_unix = rtc_to_unix(local);
	int off;

	/* Iterate once for DST boundary correctness. */
	off = io_locale_tz_offset_at(cur.timezone, cur.dst_auto, local_unix);
	long utc_unix = local_unix - (long)off * 60L;

	off = io_locale_tz_offset_at(cur.timezone, cur.dst_auto, utc_unix);
	return local_unix - (long)off * 60L;
}

const char *io_locale_month_name(int month, int zh)
{
	if (month < 1 || month > 12)
		return "";
	return zh ? months_zh[month - 1] : months_en[month - 1];
}

const char *io_locale_day_name(int weekday, int zh)
{
	if (weekday < 0 || weekday > 6)
		return "";
	return zh ? days_zh[weekday] : days_en[weekday];
}

void io_locale_format_short_date(const struct io_rtc *t, char *buf, size_t n)
{
	switch (cur.date_short) {
	case IO_DATE_SHORT_ISO:
		snprintf(buf, n, "%04u-%02u-%02u", t->year, t->month, t->day);
		break;
	case IO_DATE_SHORT_MDY:
		snprintf(buf, n, "%u/%u/%04u", t->month, t->day, t->year);
		break;
	case IO_DATE_SHORT_DMY:
		snprintf(buf, n, "%02u/%02u/%04u", t->day, t->month, t->year);
		break;
	case IO_DATE_SHORT_CN:
		snprintf(buf, n, "%04u年%u月%u日", t->year, t->month, t->day);
		break;
	case IO_DATE_SHORT_YMDSLASH:
	default:
		snprintf(buf, n, "%04u/%u/%u", t->year, t->month, t->day);
		break;
	}
}

void io_locale_format_long_date(const struct io_rtc *t, char *buf, size_t n)
{
	switch (cur.date_long) {
	case IO_DATE_LONG_EN:
		snprintf(buf, n, "%s %u, %04u", io_locale_month_name(t->month, 0),
			 t->day, t->year);
		break;
	case IO_DATE_LONG_ISO:
		snprintf(buf, n, "%04u-%02u-%02u", t->year, t->month, t->day);
		break;
	case IO_DATE_LONG_DMY:
		snprintf(buf, n, "%u %s %04u", t->day,
			 io_locale_month_name(t->month, 0), t->year);
		break;
	case IO_DATE_LONG_CN:
	default:
		snprintf(buf, n, "%04u年%u月%u日", t->year, t->month, t->day);
		break;
	}
}

void io_locale_format_short_time(const struct io_rtc *t, char *buf, size_t n)
{
	if (cur.time_short == IO_TIME_SHORT_12H) {
		int h = t->hour % 12;

		if (!h)
			h = 12;
		snprintf(buf, n, "%d:%02u %s", h, t->min, t->hour < 12 ? "AM" : "PM");
	} else if (cur.time_short == IO_TIME_SHORT_HHMM) {
		snprintf(buf, n, "%02u:%02u", t->hour, t->min);
	} else {
		snprintf(buf, n, "%u:%02u", t->hour, t->min);
	}
}

void io_locale_format_long_time(const struct io_rtc *t, char *buf, size_t n)
{
	if (cur.time_long == IO_TIME_LONG_12H) {
		int h = t->hour % 12;

		if (!h)
			h = 12;
		snprintf(buf, n, "%d:%02u:%02u %s", h, t->min, t->sec,
			 t->hour < 12 ? "AM" : "PM");
	} else if (cur.time_long == IO_TIME_LONG_HHMMSS) {
		snprintf(buf, n, "%02u:%02u:%02u", t->hour, t->min, t->sec);
	} else {
		snprintf(buf, n, "%u:%02u:%02u", t->hour, t->min, t->sec);
	}
}

static const char *const lunar_days_zh[] = {
	"初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
	"十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
	"廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"
};
static const char *const lunar_months_zh[] = {
	"正月", "二月", "三月", "四月", "五月", "六月",
	"七月", "八月", "九月", "十月", "冬月", "腊月"
};

void io_locale_format_lunar(const struct io_rtc *t, char *buf, size_t n)
{
	long target = io_locale_days_from_civil(t->year, t->month, t->day);
	int i;
	int year = -1;
	int ny_days = 0;
	const struct io_lunar_year *ly = 0;
	u32 pack;
	int ny_m, ny_d, leap;

	for (i = 0; i < io_lunar_year_count; i++) {
		pack = io_lunar_years[i].pack;
		ny_m = (int)(pack & 0xF);
		ny_d = (int)((pack >> 4) & 0x1F);
		long d = io_locale_days_from_civil(io_lunar_years[i].year, ny_m, ny_d);

		if (d <= target) {
			year = io_lunar_years[i].year;
			ny_days = (int)d;
			ly = &io_lunar_years[i];
		} else {
			break;
		}
	}
	if (!ly) {
		snprintf(buf, n, "%s", "农历--");
		return;
	}
	pack = ly->pack;
	leap = (int)((pack >> 9) & 0xF);
	u32 bits = pack >> 13;
	int offset = (int)(target - ny_days);
	int month_no = 1;
	int leap_flag = 0;
	int found = 0;
	int k = 0;

	while (month_no <= 12 && k < 13) {
		int len = (bits & (1U << k)) ? 30 : 29;

		if (offset < len) {
			found = 1;
			break;
		}
		offset -= len;
		k++;
		if (leap && month_no == leap && !leap_flag)
			leap_flag = 1;
		else {
			month_no++;
			leap_flag = 0;
		}
	}
	if (!found) {
		snprintf(buf, n, "%s", "农历--");
		return;
	}
	if (leap_flag)
		snprintf(buf, n, "农历闰%s%s", lunar_months_zh[month_no - 1], lunar_days_zh[offset]);
	else
		snprintf(buf, n, "农历%s%s", lunar_months_zh[month_no - 1], lunar_days_zh[offset]);
}


int io_locale_weekday(const struct io_rtc *t)
{
	return weekday_of(t->year, t->month, t->day);
}

void io_locale_unix_to_local(long utc_unix, struct io_rtc *out)
{
	int off = io_locale_tz_offset_at(cur.timezone, cur.dst_auto, utc_unix);

	unix_to_rtc(utc_unix + (long)off * 60L, out);
}

void io_locale_format_utc(const struct io_rtc *t, char *buf, size_t n)
{
	snprintf(buf, n, "%04u-%02u-%02u %02u:%02u:%02u UTC",
		 t->year, t->month, t->day, t->hour, t->min, t->sec);
}
