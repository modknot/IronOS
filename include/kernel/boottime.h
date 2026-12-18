/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_BOOTTIME_H
#define _IRONOS_BOOTTIME_H

#include <kernel/types.h>

void boot_time_init(void);
void boot_stage(const char *name);
u64 boot_elapsed_ms(void);
void boot_time_print(void);

#endif /* _IRONOS_BOOTTIME_H */