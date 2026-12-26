/* SPDX-License-Identifier: GPL-2.0 */
#include "sched-internal.h"
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/pipe.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/smp.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/timer.h>

int task_set_nice(u32 pid, int nice)
{
	unsigned long flags;
	struct task *t;

	if (nice < -20 || nice > 19)
		return -22;
	flags = irq_save_flags();
	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->pid == pid) {
			t->nice = nice;
			spin_unlock(&sched_lock);
			irq_restore_flags(flags);
			return 0;
		}
	}
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return -3;
}

void task_exit(void)
{
	task_exit_code(0);
}

void task_exit_code(u32 code)
{
	unsigned long flags;

	flags = irq_save_flags();
	spin_lock(&sched_lock);
	mark_dead(task_current(), code);
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	schedule();

	/* A dead task is never picked again; park it if it somehow returns. */
	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

void task_exit_code_futex(u32 code, u64 futex_key)
{
	unsigned long flags = irq_save_flags();

	spin_lock(&sched_lock);
	mark_dead(task_current(), code);
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	/* Waking after mark_dead lets joiners reclaim the user stack safely. */
	if (futex_key)
		(void)task_futex_wake(futex_key, 0x7fffffff);
	schedule();
	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

void task_exit_group(u32 code)
{
	unsigned long flags = irq_save_flags();
	struct task *t;

	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t == task_current() || t->tgid != task_current()->tgid ||
		    t->state == TASK_DEAD)
			continue;
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = code;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
	}
	mark_dead(task_current(), code);
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	schedule();

	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

long task_wait_child(u32 pid, u32 *code)
{
	for (;;) {
		unsigned long flags = irq_save_flags();
		int r;
		int found;

		spin_lock(&sched_lock);
		r = take_dead_child(pid, code);
		found = r > 0 || has_child(pid);
		spin_unlock(&sched_lock);
		irq_restore_flags(flags);
		if (r > 0)
			return r;
		if (!found)
			return -10;	/* ECHILD */
		task_sleep_ms(10);
	}
}

long task_try_wait_child(u32 pid, u32 *code)
{
	unsigned long flags = irq_save_flags();
	int r;
	int found;

	spin_lock(&sched_lock);
	r = take_dead_child(pid, code);
	if (r > 0) {
		spin_unlock(&sched_lock);
		irq_restore_flags(flags);
		return r;
	}
	found = has_child(pid);
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return found ? 0 : -10;
}

int task_signal_tgid(u32 tgid, u32 sig)
{
	unsigned long flags = irq_save_flags();
	struct task *t;
	struct task *target = 0;
	int ret = -3;	/* ESRCH */

	if (!sig)
		sig = 0;
	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->tgid != tgid)
			continue;
		if (sig == 0) {
			ret = t->state == TASK_DEAD ? -3 : 0;
			if (ret == 0)
				break;
			continue;
		}
		if (t->state == TASK_DEAD)
			continue;
		ret = 0;
		if (sig != 9 && task_has_signal_handler(t, sig)) {
			if (!target)
				target = t;
			continue;
		}
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = 128 + sig;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
		if (t == task_current())
			sched_mark_current_resched();
	}
	if (target && sig != 9) {
		target->sig_pending |= 1u << sig;
		if (target->state == TASK_SLEEPING)
			task_wake(target);
		if (target == task_current())
			sched_mark_current_resched();
	}
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return ret;
}

int task_signal(u32 pid, u32 sig)
{
	unsigned long flags = irq_save_flags();
	struct task *t;
	int ret = -3;	/* ESRCH */

	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->pid != pid)
			continue;
		if (sig == 0) {
			ret = 0;
			break;
		}
		if (t->state == TASK_DEAD) {
			ret = -3;
			break;
		}
		if (sig != 9 && task_has_signal_handler(t, sig)) {
			t->sig_pending |= 1u << sig;
			if (t->state == TASK_SLEEPING)
				task_wake(t);
			if (t == task_current())
				sched_mark_current_resched();
			ret = 0;
			break;
		}
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = 128 + sig;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
		if (t == task_current())
			sched_mark_current_resched();
		ret = 0;
		break;
	}
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return ret;
}

static int affinity_target_locked(u32 pid, struct task **out)
{
	struct task *t;

	if (!pid)
		pid = task_current()->pid;
	for (t = all_head; t; t = t->all_next) {
		if (t->pid == pid) {
			*out = t;
			return 0;
		}
	}
	/* A process id selects the thread-group leader. */
	for (t = all_head; t; t = t->all_next) {
		if (t->tgid == pid && t->pid == t->tgid) {
			*out = t;
			return 0;
		}
	}
	return -ESRCH;
}

long task_get_affinity(u32 pid, u64 *mask)
{
	unsigned long flags;
	struct task *t;
	long ret;

	if (!mask)
		return -EINVAL;
	flags = irq_save_flags();
	spin_lock(&sched_lock);
	ret = affinity_target_locked(pid, &t);
	if (ret == 0)
		*mask = task_allowed_mask(t);
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return ret;
}

long task_set_affinity(u32 pid, u64 mask)
{
	unsigned long flags;
	struct task *t;
	u64 allowed;
	long ret;

	allowed = mask & online_cpu_mask();
	if (!allowed)
		return -EINVAL;
	flags = irq_save_flags();
	spin_lock(&sched_lock);
	ret = affinity_target_locked(pid, &t);
	if (ret == 0) {
		t->cpu_affinity = allowed;
		if (t == task_current())
			sched_kick(smp_cpu_index());
	}
	spin_unlock(&sched_lock);
	irq_restore_flags(flags);
	return ret;
}
