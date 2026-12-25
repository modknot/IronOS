/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/ptrace.h>
#include <ironos/signal.h>
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/string.h>
#include <kernel/vmm.h>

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
	t->sig->flags[sig] = handler ? IRONOS_SA_FRAME : 0;
	if (!handler)
		t->sig_pending &= ~(1u << sig);
	return 0;
}

int task_rt_sigaction(struct task *t, u32 sig, u64 handler, u64 restorer,
		      u32 flags)
{
	if (!t || !t->sig || !sig || sig > TASK_SIG_MAX)
		return -EINVAL;
	if (sig == 9 || (handler && !restorer))
		return -EINVAL;
	t->sig->handler[sig] = handler;
	t->sig->restorer[sig] = restorer;
	t->sig->flags[sig] = handler ?
		(IRONOS_SA_FRAME | (flags & (IRONOS_SA_SIGINFO |
					     IRONOS_SA_ONSTACK |
					     IRONOS_SA_RESTART |
					     IRONOS_SA_NODEFER))) : 0;
	if (!handler)
		t->sig_pending &= ~(1u << sig);
	return 0;
}

static void fill_ucontext(struct ironos_ucontext *uc, struct pt_regs *regs,
			  u64 cr2)
{
	u64 *g = uc->uc_mcontext.gregs;

	memset(uc, 0, sizeof(*uc));
	g[IRONOS_REG_R8] = regs->r8;
	g[IRONOS_REG_R9] = regs->r9;
	g[IRONOS_REG_R10] = regs->r10;
	g[IRONOS_REG_R11] = regs->r11;
	g[IRONOS_REG_R12] = regs->r12;
	g[IRONOS_REG_R13] = regs->r13;
	g[IRONOS_REG_R14] = regs->r14;
	g[IRONOS_REG_R15] = regs->r15;
	g[IRONOS_REG_RDI] = regs->rdi;
	g[IRONOS_REG_RSI] = regs->rsi;
	g[IRONOS_REG_RBP] = regs->rbp;
	g[IRONOS_REG_RBX] = regs->rbx;
	g[IRONOS_REG_RDX] = regs->rdx;
	g[IRONOS_REG_RAX] = regs->rax;
	g[IRONOS_REG_RCX] = regs->rcx;
	g[IRONOS_REG_RSP] = regs->rsp;
	g[IRONOS_REG_RIP] = regs->rip;
	g[IRONOS_REG_EFL] = regs->rflags;
	g[IRONOS_REG_CSGSFS] = (regs->cs & 0xffffu) |
			       ((regs->ss & 0xffffu) << 16);
	g[IRONOS_REG_ERR] = regs->error;
	g[IRONOS_REG_TRAPNO] = regs->vector;
	g[IRONOS_REG_CR2] = cr2;
}

static void restore_ucontext(struct pt_regs *regs,
			     const struct ironos_ucontext *uc)
{
	const u64 *g = uc->uc_mcontext.gregs;

	regs->r8 = g[IRONOS_REG_R8];
	regs->r9 = g[IRONOS_REG_R9];
	regs->r10 = g[IRONOS_REG_R10];
	regs->r11 = g[IRONOS_REG_R11];
	regs->r12 = g[IRONOS_REG_R12];
	regs->r13 = g[IRONOS_REG_R13];
	regs->r14 = g[IRONOS_REG_R14];
	regs->r15 = g[IRONOS_REG_R15];
	regs->rdi = g[IRONOS_REG_RDI];
	regs->rsi = g[IRONOS_REG_RSI];
	regs->rbp = g[IRONOS_REG_RBP];
	regs->rbx = g[IRONOS_REG_RBX];
	regs->rdx = g[IRONOS_REG_RDX];
	regs->rax = g[IRONOS_REG_RAX];
	regs->rcx = g[IRONOS_REG_RCX];
	regs->rsp = g[IRONOS_REG_RSP];
	regs->rip = g[IRONOS_REG_RIP];
	regs->rflags = g[IRONOS_REG_EFL];
	regs->cs = (u16)(g[IRONOS_REG_CSGSFS] & 0xffffu);
	regs->ss = (u16)((g[IRONOS_REG_CSGSFS] >> 16) & 0xffffu);
}

int task_sigreturn(struct task *t, struct pt_regs *regs)
{
	u64 saved[TASK_SIG_FRAME_WORDS];
	u32 depth;
	u32 cr3;

	if (!t || !regs || !t->sig_depth)
		return -EINVAL;
	depth = --t->sig_depth;
	if (t->sig_user_frame[depth]) {
		struct ironos_ucontext uc;
		u64 base = regs->rsp;
		u64 end = base + sizeof(uc);
		u64 page;

		if (end < base)
			return -EINVAL;
		for (page = base & PAGE_MASK; page < end; page += PAGE_SIZE) {
			if (!rust_vmm_translate(t->cr3, page))
				return -EINVAL;
		}
		cr3 = read_cr3();
		if (cr3 != t->cr3)
			write_cr3(t->cr3);
		memcpy(&uc, (const void *)(uintptr_t)base, sizeof(uc));
		if (cr3 != t->cr3)
			write_cr3(cr3);
		restore_ucontext(regs, &uc);
		t->sig_blocked = (u32)uc.uc_sigmask[0] & 0xfffffffdU;
		if (t->sig_on_alt[depth]) {
			t->sig_on_alt[depth] = 0;
			t->sig_alt_flags &= ~IRONOS_SS_ONSTACK;
		}
		return 0;
	}
	memcpy(saved, t->sig_frame[depth], sizeof(saved));
	memcpy(regs, saved, sizeof(saved));
	t->sig_blocked = t->sig_saved_mask[depth];
	return 0;
}

int task_raise_signal(struct pt_regs *regs, u32 sig, u64 fault_addr,
		      u32 fault_code)
{
	struct task *t = task_current();
	u32 depth;
	u32 bit;

	if (!t || !t->sig || !regs || !(t->flags & TASK_FLAG_USER))
		return 0;
	if (!sig || sig > TASK_SIG_MAX || !t->sig->handler[sig])
		return 0;
	bit = 1u << sig;
	if (t->sig_blocked & bit)
		return 0;
	depth = t->sig_depth;
	t->sig_fault_addr = fault_addr;
	t->sig_fault_code = fault_code;
	t->sig_pending |= bit;
	task_deliver_signal(regs);
	if (t->sig_depth != depth) {
		t->sig_fault_addr = 0;
		t->sig_fault_code = 0;
		return 1;
	}
	t->sig_pending &= ~bit;
	t->sig_fault_addr = 0;
	t->sig_fault_code = 0;
	return 0;
}

static int deliver_frame_signal(struct task *t, struct pt_regs *regs,
				u32 sig, u64 restorer, u32 flags)
{
	struct ironos_sigframe frame;
	u64 frame_base;
	u64 sp_entry;
	u64 frame_end;
	u64 page;
	u32 cr3;
	u32 fcode = t->sig_fault_code;
	u64 faddr = t->sig_fault_addr;
	u64 stack_rsp = regs->rsp;
	u64 stack_base = USER_STACK_BASE;
	u64 stack_top = USER_STACK_TOP;
	int on_alt = 0;

	if ((flags & IRONOS_SA_ONSTACK) && t->sig_alt_sp &&
	    !(t->sig_alt_flags & IRONOS_SS_ONSTACK)) {
		stack_base = t->sig_alt_sp;
		stack_top = t->sig_alt_sp + t->sig_alt_size;
		stack_rsp = stack_top;
		on_alt = 1;
	}
	frame_base = (stack_rsp - sizeof(frame)) & ~15ULL;
	sp_entry = frame_base - 8;
	frame_end = frame_base + sizeof(frame);
	if (frame_base < stack_base || sp_entry < stack_base ||
	    frame_end > stack_top)
		return -1;
	for (page = sp_entry & PAGE_MASK; page < frame_end; page += PAGE_SIZE) {
		if (!rust_vmm_translate(t->cr3, page))
			return -1;
	}

	memset(&frame, 0, sizeof(frame));
	fill_ucontext(&frame.uc, regs, fcode ? faddr : 0);
	frame.uc.uc_sigmask[0] = t->sig_blocked;
	if (on_alt) {
		frame.uc.uc_stack.ss_sp = (void *)(uintptr_t)t->sig_alt_sp;
		frame.uc.uc_stack.ss_size = t->sig_alt_size;
		frame.uc.uc_stack.ss_flags = 0;
	}
	frame.info.si_signo = (int32_t)sig;
	frame.info.si_errno = 0;
	if (fcode) {
		frame.info.si_code = (int32_t)fcode;
		if (fcode == IRONOS_SEGV_MAPERR || fcode == IRONOS_SEGV_ACCERR)
			frame.info.fields.fault.si_addr = (void *)(uintptr_t)faddr;
	} else {
		frame.info.si_code = IRONOS_SI_USER;
	}
	frame.magic = IRONOS_SIGFRAME_MAGIC;

	cr3 = read_cr3();
	if (cr3 != t->cr3)
		write_cr3(t->cr3);
	*(u64 *)(uintptr_t)sp_entry = restorer;
	memcpy((void *)(uintptr_t)frame_base, &frame, sizeof(frame));
	if (cr3 != t->cr3)
		write_cr3(cr3);

	t->sig_user_frame[t->sig_depth] = 1;
	t->sig_on_alt[t->sig_depth] = (u8)on_alt;
	if (on_alt)
		t->sig_alt_flags |= IRONOS_SS_ONSTACK;
	t->sig_depth++;
	t->sig_pending &= ~(1u << sig);
	t->sig_blocked |= 1u << sig;
	t->sig_fault_code = 0;
	t->sig_fault_addr = 0;

	regs->rsp = sp_entry;
	regs->rdi = sig;
	if (flags & IRONOS_SA_SIGINFO) {
		regs->rsi = frame_base +
			__builtin_offsetof(struct ironos_sigframe, info);
		regs->rdx = frame_base;
	} else {
		regs->rsi = 0;
		regs->rdx = 0;
	}
	regs->rip = t->sig->handler[sig];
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
	if ((regs->cs & 3) != 3)
		return;
	pending = t->sig_pending & ~t->sig_blocked;
	if (!pending || t->sig_depth >= TASK_SIG_DEPTH)
		return;

	for (sig = 1; sig <= TASK_SIG_MAX; sig++) {
		if (!(pending & (1u << sig)))
			continue;
		if (!t->sig->handler[sig]) {
			t->sig_pending &= ~(1u << sig);
			continue;
		}
		restorer = t->sig->restorer[sig];
		if (!restorer)
			return;
		if (t->sig->flags[sig] & IRONOS_SA_FRAME) {
			if (deliver_frame_signal(t, regs, sig, restorer,
						 t->sig->flags[sig]) == 0)
				return;
			continue;
		}
		newrsp = regs->rsp - 8;
		if (newrsp < USER_STACK_BASE || newrsp + 8 > USER_STACK_TOP)
			return;

		memcpy(t->sig_frame[t->sig_depth], regs, sizeof(*regs));
		t->sig_user_frame[t->sig_depth] = 0;
		t->sig_saved_mask[t->sig_depth] = t->sig_blocked;
		t->sig_depth++;
		t->sig_pending &= ~(1u << sig);
		t->sig_blocked |= 1u << sig;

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