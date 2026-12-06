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
