/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHELL_H
#define _IRONOS_SHELL_H

#include <kernel/types.h>

void shell_init(void);
void shell_begin(void);
void shell_feed_char(char c);
void shell_run(void);

#endif /* _IRONOS_SHELL_H */
