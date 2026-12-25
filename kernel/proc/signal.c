/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/ptrace.h>
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/string.h>

int task_has_signal_handler(struct task *t, u32 sig)
{
	if (!t || !t->sig || !sig || sig > TASK_SIG_MAX || sig == 9)
		return 0;
	return t->sig->handler[sig] != 0;
}

int task_sigaction(struct task *t, u32 sig, u64 handler, u64 restorer)
{
	if (!t || !t->sig || !sig || sig > TASK_SIG_MAX)
		return -EINVAL;
	if (sig == 9 || (handler && !restorer))
		return -EINVAL;
	t->sig->handler[sig] = handler;
	t->sig->restorer[sig] = restorer;
	if (!handler)
		t->sig_pending &= ~(1u << sig);
	return 0;
}

int task_sigreturn(struct task *t, struct pt_regs *regs)
{
	u64 saved[TASK_SIG_FRAME_WORDS];

	if (!t || !regs || !t->sig_depth)
		return -EINVAL;
	t->sig_depth--;
	memcpy(saved, t->sig_frame[t->sig_depth], sizeof(saved));
	memcpy(regs, saved, sizeof(saved));
	return 0;
}

int task_raise_signal(struct pt_regs *regs, u32 sig)
{
	struct task *t = task_current();
	u32 depth;
	u32 bit;

	if (!t || !t->sig || !regs || !(t->flags & TASK_FLAG_USER))
		return 0;
	if (!sig || sig > TASK_SIG_MAX || !t->sig->handler[sig])
		return 0;
	bit = 1u << sig;
	depth = t->sig_depth;
	t->sig_pending |= bit;
	task_deliver_signal(regs);
	if (t->sig_depth != depth)
		return 1;
	t->sig_pending &= ~bit;
	return 0;
}

void task_deliver_signal(struct pt_regs *regs)
{
	struct task *t = task_current();
	u32 pending;
	u32 sig;
	u64 cr3;
	u64 newrsp;
	u64 restorer;

	if (!t || !regs || !(t->flags & TASK_FLAG_USER) || !t->sig)
		return;
	if ((regs->cs & 3) != 3 || !t->sig_pending)
		return;
	if (t->sig_depth >= TASK_SIG_DEPTH)
		return;

	pending = t->sig_pending;
	for (sig = 1; sig <= TASK_SIG_MAX; sig++) {
		if (!(pending & (1u << sig)))
			continue;
		if (!t->sig->handler[sig]) {
			t->sig_pending &= ~(1u << sig);
			continue;
		}
		restorer = t->sig->restorer[sig];
		newrsp = regs->rsp - 8;
		if (!restorer || newrsp < USER_STACK_BASE ||
		    newrsp + 8 > USER_STACK_TOP)
			return;

		memcpy(t->sig_frame[t->sig_depth], regs, sizeof(*regs));
		t->sig_depth++;
		t->sig_pending &= ~(1u << sig);

		cr3 = read_cr3();
		if (cr3 != t->cr3)
			write_cr3(t->cr3);
		*(u64 *)(uintptr_t)newrsp = restorer;
		if (cr3 != t->cr3)
			write_cr3(cr3);

		regs->rsp = newrsp;
		regs->rdi = sig;
		regs->rip = t->sig->handler[sig];
		return;
	}
}