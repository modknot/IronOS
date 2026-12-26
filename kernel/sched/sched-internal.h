/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _SCHED_INTERNAL_H
#define _SCHED_INTERNAL_H

#include <kernel/types.h>
#include <kernel/sched.h>
#include <kernel/spinlock.h>

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

extern spinlock_t sched_lock;
extern struct task *all_head;

void task_wake(struct task *t);
void sched_kick(u32 cpu);
void sched_mark_current_resched(void);
u64 online_cpu_mask(void);
u64 task_allowed_mask(struct task *t);
void mark_dead(struct task *t, u32 code);
int take_dead_child(u32 pid, u32 *code);
int has_child(u32 pid);

#endif
