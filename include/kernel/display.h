/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_DISPLAY_H
#define _IRONOS_DISPLAY_H

#include <kernel/types.h>
#include <ironos/syscall.h>

void display_init(u64 phys, u32 width, u32 height, u32 stride, u32 format);
void display_init_second(u64 phys, u32 width, u32 height, u32 stride, u32 format);
int display_info(struct ironos_display *out);
void *display_map_user(void);

#endif