/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/irq.h>
#include <asm/ptrace.h>
#include <ironos/signal.h>
#include <kernel/printk.h>
#include <kernel/lapic.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/syscall.h>
#include <kernel/types.h>

extern u64 kernel_image_start;
extern u64 kernel_image_end;

static const char *exception_names[32] = {
	"divide error",
	"debug",
	"non-maskable interrupt",
	"breakpoint",
	"overflow",
	"bound range exceeded",
	"invalid opcode",
	"device not available",
	"double fault",
	"coprocessor segment overrun",
	"invalid TSS",
	"segment not present",
	"stack-segment fault",
	"general protection fault",
	"page fault",
	"reserved",
	"x87 floating point",
	"alignment check",
	"machine check",
	"SIMD floating point",
	"virtualization",
	"control protection",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
	"reserved",
};

static u32 exception_signal(u64 vector)
{
	switch (vector) {
	case 0:
	case 16:
	case 19:
		return 8;	/* SIGFPE */
	case 1:
	case 3:
		return 5;	/* SIGTRAP */
	case 6:
		return 4;	/* SIGILL */
	case 11:
	case 12:
	case 17:
		return 7;	/* SIGBUS */
	default:
		return 11;	/* SIGSEGV */
	}
}

static void do_exception(struct pt_regs *regs)
{
	const char *name = "unknown";
	u32 sig;

	if ((regs->cs & 3) == 3) {
		if (regs->vector == 14 && !(regs->error & 1) &&
		    user_handle_page_fault(read_cr2()) == 0)
			return;
		sig = exception_signal(regs->vector);
		{
			u64 fault_addr = regs->vector == 14 ? read_cr2() : 0;
			u32 fault_code = (regs->vector == 14 &&
					  (regs->error & 1)) ?
				IRONOS_SEGV_ACCERR : IRONOS_SEGV_MAPERR;

			if (task_raise_signal(regs, sig, fault_addr,
					      fault_code))
				return;
		}
		if (regs->vector < 32)
			name = exception_names[regs->vector];
		printk("user: pid %u terminated by %s at 0x%llx\n",
		       task_current()->pid, name,
		       (unsigned long long)regs->rip);
		if (regs->vector == 14)
			printk("user: cr2=0x%llx error=0x%llx\n",
			       (unsigned long long)read_cr2(),
			       (unsigned long long)regs->error);
		task_exit_group(128 + sig);
		return;
	}

	if (regs->vector < 32)
		name = exception_names[regs->vector];

	printk("\n%s at 0x%p (vector %llu, error 0x%llx)\n",
	       name, (void *)regs->rip,
	       (unsigned long long)regs->vector,
	       (unsigned long long)regs->error);
	printk("rax=0x%llx rbx=0x%llx rcx=0x%llx rdx=0x%llx\n",
	       (unsigned long long)regs->rax, (unsigned long long)regs->rbx,
	       (unsigned long long)regs->rcx, (unsigned long long)regs->rdx);
	printk("rsi=0x%llx rdi=0x%llx rbp=0x%llx rsp=0x%llx\n",
	       (unsigned long long)regs->rsi, (unsigned long long)regs->rdi,
	       (unsigned long long)regs->rbp, (unsigned long long)regs->rsp);
	printk("r8=0x%llx r9=0x%llx r10=0x%llx r11=0x%llx\n",
	       (unsigned long long)regs->r8, (unsigned long long)regs->r9,
	       (unsigned long long)regs->r10, (unsigned long long)regs->r11);
	printk("r12=0x%llx r13=0x%llx r14=0x%llx r15=0x%llx\n",
	       (unsigned long long)regs->r12, (unsigned long long)regs->r13,
	       (unsigned long long)regs->r14, (unsigned long long)regs->r15);
	printk("rflags=0x%llx cs=0x%llx ss=0x%llx rip=0x%llx\n",
	       (unsigned long long)regs->rflags, (unsigned long long)regs->cs,
	       (unsigned long long)regs->ss, (unsigned long long)regs->rip);

	if (regs->vector == 14)
		printk("cr2=0x%llx\n", (unsigned long long)read_cr2());
	{
		u64 *sp = (u64 *)regs->rsp;
		int i;

		for (i = 0; i < 24; i++) {
			u64 v = sp[i];
			if (v >= kernel_image_start && v < kernel_image_end)
				printk("stack[%d]=0x%llx off=0x%llx\n", i,
				       (unsigned long long)v,
				       (unsigned long long)(v - kernel_image_start));
		}
	}
	panic("unhandled exception %llu", (unsigned long long)regs->vector);
}

void do_interrupt(struct pt_regs *regs) __attribute__((sysv_abi));

void do_interrupt(struct pt_regs *regs)
{
	if (regs->vector < 32) {
		do_exception(regs);
		return;
	}

	if (regs->vector < 48) {
		do_irq(regs->vector - 32);
		task_deliver_signal(regs);
		return;
	}

	if (regs->vector == 0x80) {
		do_syscall(regs);
		task_deliver_signal(regs);
		return;
	}

	if (regs->vector >= 0x40 && regs->vector < 0x50) {
		lapic_dispatch(regs->vector);
		task_deliver_signal(regs);
		return;
	}

	printk("spurious interrupt vector %llu\n",
	       (unsigned long long)regs->vector);
}
