/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Dispatcher. Runs on the syscall stack with the user table still active,
 * so user buffers are readable once the range check passes.
 */

#include <asm/io.h>
#include <asm/ptrace.h>
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/syscall.h>
#include <kernel/types.h>

#define USER_IO_MAX 4096

extern u64 kernel_cr3_save;
u64 rust_vmm_translate(u64 space, u64 virt);

static int user_range_mapped(u64 space, u64 addr, u64 len)
{
	u64 end;
	u64 page;

	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    len > USER_IO_MAX || addr + len < addr ||
	    addr + len > USER_REGION_END)
		return 0;
	if (!len)
		return 1;

	end = addr + len - 1;
	for (page = addr & ~0xfffULL; page <= end; page += 0x1000) {
		if (!rust_vmm_translate(space, page))
			return 0;
	}
	return 1;
}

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

		if (!user_range_mapped(user_cr3, addr, len)) {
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

static long linux_write(u64 fd, u64 addr, u64 len)
{
	char *kbuf = task_current()->io_buf;
	u64 user_cr3 = read_cr3();
	u64 i;

	if (fd != 1 && fd != 2)
		return -EBADF;
	if (len > USER_IO_MAX)
		return -EINVAL;
	if (!len)
		return 0;
	if (!kbuf || !user_range_mapped(user_cr3, addr, len))
		return -EFAULT;

	for (i = 0; i < len; i++)
		kbuf[i] = ((const char *)(uintptr_t)addr)[i];

	write_cr3(kernel_cr3_save);
	for (i = 0; i < len; i++)
		printk("%c", kbuf[i]);
	write_cr3(user_cr3);
	return (long)len;
}

long linux_syscall_dispatch(u64 number, u64 arg0, u64 arg1, u64 arg2,
			    u64 arg3, u64 arg4, u64 arg5)
{
	(void)arg3;
	(void)arg4;
	(void)arg5;

	switch (number) {
	case LINUX_SYS_WRITE:
		return linux_write(arg0, arg1, arg2);
	case LINUX_SYS_GETPID:
		return task_current()->pid;
	case LINUX_SYS_EXIT:
	case LINUX_SYS_EXIT_GROUP:
		task_exit();
		return 0;
	default:
		return -ENOSYS;
	}
}
