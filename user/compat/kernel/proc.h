/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PROC_H
#define _IRONOS_PROC_H
#include <kernel/types.h>
#define USER_HEAP_PAGES 16384
#define USER_HEAP_BASE 0x0000004000000000ULL
#define USER_HEAP_END (USER_HEAP_BASE + USER_HEAP_PAGES * 0x1000ULL)
int user_spawn(void);
int user_exec(const char *path, int argc, char **argv);
int user_exec_waited(const char *path, int argc, char **argv, u32 parent_pid);
#endif
