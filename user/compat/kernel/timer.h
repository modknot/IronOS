/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_TIMER_H
#define _IRONOS_TIMER_H
#include <kernel/types.h>
#define HZ 1000
u64 get_jiffies(void);
unsigned int get_uptime_seconds(void);
void task_sleep_ms(u32 ms);
static inline void timer_delay_ms(u32 ms) { task_sleep_ms(ms); }
#endif
