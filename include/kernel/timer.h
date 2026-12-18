/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_TIMER_H
#define _IRONOS_TIMER_H

#include <kernel/types.h>

#define HZ 1000

void timer_init(void);
u64 get_jiffies(void);
unsigned int get_uptime_seconds(void);
void timer_delay_ms(u32 ms);
u64 timer_tsc_now(void);
u64 timer_tsc_per_ms(void);

#endif /* _IRONOS_TIMER_H */
