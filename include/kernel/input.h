/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_INPUT_H
#define _IRONOS_INPUT_H

#include <kernel/types.h>
#include <ironos/syscall.h>

void input_init(void);
void input_mouse_push(s8 dx, s8 dy, u8 buttons);
void input_mouse_push_wheel(s8 dx, s8 dy, u8 buttons, s8 wheel);
int input_poll(struct ironos_input_event *out, size_t max);
int input_inject(const struct ironos_input_event *ev);
int input_desktop_claimed(void);

#endif