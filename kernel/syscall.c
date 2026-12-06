/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Dispatcher. Runs on the syscall stack with the user table still active,
 * so user buffers are readable once the range check passes.
 */

#include <asm/io.h>
#include <asm/ptrace.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/syscall.h>
#include <kernel/types.h>

#define USER_CODE_BASE 0x0000008000000000ULL
#define USER_REGION_END (USER_CODE_BASE + 0x2000ULL)
#define USER_IO_MAX 4096

extern u64 kernel_cr3_save;

void do_syscall(struct pt_regs *regs)
{
	switch (regs->rax) {
	case SYS_EXIT:
		task_exit();
		return;

	case SYS_WRITE: {
		const char *buf = (const char *)(uintptr_t)regs->rdi;
		u64 len = regs->rsi;
		u64 addr = (u64)(uintptr_t)buf;
		u64 i;
		char *kbuf = task_current()->io_buf;
		u64 user_cr3 = read_cr3();

		if (!kbuf) {
			regs->rax = (u64)-1;
			return;
		}

		if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
		    len > USER_IO_MAX ||
		    addr + len > USER_REGION_END) {
			regs->rax = (u64)-1;
			return;
		}

		for (i = 0; i < len; i++)
			kbuf[i] = buf[i];

		/*
		 * The user table does not map the framebuffer.  printk draws to
		 * both the UART and the framebuffer, so run it under the kernel
		 * table and hand the user table back before returning.
		 */
		write_cr3(kernel_cr3_save);
		for (i = 0; i < len; i++)
			printk("%c", kbuf[i]);
		write_cr3(user_cr3);

		regs->rax = len;
		return;
	}

	case SYS_GETPID:
		regs->rax = task_current()->pid;
		return;

	case SYS_SLEEP:
		task_sleep_ms((u32)regs->rdi);
		regs->rax = 0;
		return;

	default:
		regs->rax = (u64)-1;
		return;
	}
}
