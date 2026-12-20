/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHELL_H
#define _IRONOS_SHELL_H
#include <kernel/fs.h>
#include <kernel/security.h>
#ifndef SHELL_LINE_MAX
#define SHELL_LINE_MAX 256
#endif
#define SHELL_ARG_MAX 16
const char *shell_current_login(void);
int shell_verify_password(const char *password);
int gui_lock_screen(void);
#endif
