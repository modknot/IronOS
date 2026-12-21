/* SPDX-License-Identifier: GPL-2.0 */
/*
 * CMOS real-time clock on ports 0x70/0x71. Values are BCD unless status
 * register B says otherwise; bit 1 selects 24-hour mode.
 */

#include <asm/io.h>
#include <kernel/printk.h>
#include <kernel/rtc.h>
#include <kernel/types.h>

#define RTC_ADDR 0x70
#define RTC_DATA 0x71

#define RTC_SEC   0x00
#define RTC_MIN   0x02
#define RTC_HOUR  0x04
#define RTC_DAY   0x07
#define RTC_MONTH 0x08
#define RTC_YEAR  0x09
#define RTC_STATB 0x0b
#define RTC_STATC 0x0c

static u8 cmos_read(u8 index)
{
	outb(index, RTC_ADDR);
	return inb(RTC_DATA);
}

static int rtc_wait_ready(void)
{
	u32 i;

	for (i = 0; i < 100000; i++) {
		if (!(cmos_read(RTC_STATC) & 0x80))
			return 0;
	}
	return -1;
}

static u8 bcd_to_bin(u8 v)
{
	return (u8)((v & 0x0f) + ((v >> 4) * 10));
}

static u8 bin_to_bcd(u8 v)
{
	return (u8)(((v / 10) << 4) | (v % 10));
}

static void cmos_write(u8 index, u8 value)
{
	outb(index, RTC_ADDR);
	outb(value, RTC_DATA);
}

int rtc_read(struct rtc_time *t)
{
	u8 sec, min, hour, day, month, year, statb;
	u8 pm = 0;

	if (!t)
		return -1;

	if (rtc_wait_ready() < 0)
		return -1;

	sec = cmos_read(RTC_SEC);
	min = cmos_read(RTC_MIN);
	hour = cmos_read(RTC_HOUR);
	day = cmos_read(RTC_DAY);
	month = cmos_read(RTC_MONTH);
	year = cmos_read(RTC_YEAR);
	statb = cmos_read(RTC_STATB);

	if (hour & 0x80) {
		pm = 1;
		hour &= 0x7f;
	}

	if (!(statb & 0x04)) {
		sec = bcd_to_bin(sec);
		min = bcd_to_bin(min);
		hour = bcd_to_bin(hour);
		day = bcd_to_bin(day);
		month = bcd_to_bin(month);
		year = bcd_to_bin(year);
	}

	if (!(statb & 0x02)) {
		if (hour == 12)
			hour = 0;
		if (pm)
			hour += 12;
	}

	t->sec = sec;
	t->min = min;
	t->hour = hour;
	t->day = day;
	t->month = month;
	t->year = (u16)(2000 + year);

	return 0;
}

int rtc_format(char *buf, size_t len)
{
	struct rtc_time t;

	if (rtc_read(&t) < 0)
		return -1;

	snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u",
		 (unsigned int)t.year, t.month, t.day,
		 t.hour, t.min, t.sec);

	return 0;
}

int rtc_set_unix(u64 unix_seconds)
{
	u64 days = unix_seconds / 86400;
	u32 sod = (u32)(unix_seconds % 86400);
	u64 z = days + 719468;
	u64 era = z / 146097;
	u64 doe = z - era * 146097;
	u64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	u64 year = yoe + era * 400;
	u64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	u64 mp = (5 * doy + 2) / 153;
	u32 day = (u32)(doy - (153 * mp + 2) / 5 + 1);
	u32 month = (u32)(mp < 10 ? mp + 3 : mp - 9);
	u32 hour;
	u32 min;
	u32 sec;
	u8 statb;
	u8 save;

	year += month <= 2;
	if (year < 2000 || year > 2099)
		return -1;
	hour = sod / 3600;
	min = (sod / 60) % 60;
	sec = sod % 60;
	if (rtc_wait_ready() < 0)
		return -1;
	statb = cmos_read(RTC_STATB);
	save = statb;
	statb |= 0x80;
	cmos_write(RTC_STATB, statb);
	cmos_write(RTC_SEC, (save & 0x04) ? (u8)sec : bin_to_bcd((u8)sec));
	cmos_write(RTC_MIN, (save & 0x04) ? (u8)min : bin_to_bcd((u8)min));
	cmos_write(RTC_HOUR, (save & 0x04) ? (u8)hour : bin_to_bcd((u8)hour));
	cmos_write(RTC_DAY, (save & 0x04) ? (u8)day : bin_to_bcd((u8)day));
	cmos_write(RTC_MONTH, (save & 0x04) ? (u8)month : bin_to_bcd((u8)month));
	cmos_write(RTC_YEAR, (save & 0x04) ? (u8)(year - 2000) :
		   bin_to_bcd((u8)(year - 2000)));
	cmos_write(RTC_STATB, save & ~0x80);
	return 0;
}
