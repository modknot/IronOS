/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_TTY_H
#define _IRONOS_TTY_H

#include <kernel/types.h>

void tty_init(void);
void tty_input_char(int c);
int tty_poll_raw(char *buf, size_t size);
int tty_poll_serial(void);
int tty_poll_idle(void);
void tty_set_fg(u32 pid);
u32 tty_get_fg(void);
void tty_set_enabled(int enabled);
int tty_enabled(void);
void tty_set_login(const char *name);
const char *tty_get_login(void);

#endif