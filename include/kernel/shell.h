/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHELL_H
#define _IRONOS_SHELL_H

#include <kernel/types.h>

void shell_init(void);
void shell_begin(void);
void shell_feed_char(char c);
void shell_run(void);
void shell_job_tick(void);
int shell_job_active(void);
void shell_interrupt_foreground(void);
int shell_fg_read(u32 pid, char *buf, size_t size);
const char *shell_current_login(void);
int shell_verify_password(const char *password);

#endif /* _IRONOS_SHELL_H */
