/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_TIME_H
#define _IRONOS_IO_TIME_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_HZ 1000

struct io_rtc {
	u16 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 min;
	u8 sec;
};

struct io_file_time {
	u32 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 minute;
	u8 second;
};

u64 io_jiffies(void);
unsigned int io_uptime_seconds(void);
unsigned long io_uptime_ms(void);
long io_time_get(struct io_file_time *out);
int io_rtc_read(struct io_rtc *t);
int io_rtc_format(char *buf, size_t len);
long io_time_unix(void);
int io_time_set_unix(long unix_seconds);
void io_boot_time_print(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_TIME_H */
