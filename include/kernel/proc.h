/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PROC_H
#define _IRONOS_PROC_H

#include <kernel/types.h>

/* Virtual layout of the demo user address space. */
#define USER_CODE_BASE  0x0000008000000000ULL
#define USER_STACK_BASE 0x0000008000001000ULL
#define USER_STACK_TOP  (USER_STACK_BASE + 0x1000ULL)

int user_spawn(void);

#endif /* _IRONOS_PROC_H */
