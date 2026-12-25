/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_SHELL_H
#define _IRONOS_IO_SHELL_H

#ifdef __cplusplus
extern "C" {
#endif
#include <ironos/io/fs.h>
#include <ironos/io/auth.h>
#ifndef SHELL_LINE_MAX
#define SHELL_LINE_MAX 256
#endif
#define SHELL_ARG_MAX 16
const char *shell_current_login(void);
int shell_verify_password(const char *password);
int gui_lock_screen(void);
#ifdef __cplusplus
}
#endif

#endif
