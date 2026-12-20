/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SCHED_H
#define _IRONOS_SCHED_H
#include <kernel/types.h>
#define TASK_NAME_LEN 16
#define TASK_PARENT_NONE 0
struct task {
	u32 pid;
	char name[TASK_NAME_LEN];
};
struct task *task_current(void);
void task_yield(void);
void task_sleep_ms(u32 ms);
int task_signal(u32 pid, u32 sig);
long task_try_wait_child(u32 pid, u32 *code);
#endif
