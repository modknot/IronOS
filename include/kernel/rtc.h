/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_RTC_H
#define _IRONOS_RTC_H

#include <kernel/types.h>

struct rtc_time {
	u16 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 min;
	u8 sec;
};

int rtc_read(struct rtc_time *t);
int rtc_format(char *buf, size_t len);

#endif /* _IRONOS_RTC_H */
