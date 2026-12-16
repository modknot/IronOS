/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Dispatcher. Runs on the task's kernel stack with the user table still
 * active, so user buffers are reachable once the range check passes.
 * VFS calls run under kernel_cr3_save and switch back before returning.
 */

#include <asm/io.h>
#include <asm/ptrace.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/syscall.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define USER_IO_MAX 4096

/* Must match include/ironos/syscall.h. */
#define OPEN_READ 1
#define OPEN_WRITE 2
#define OPEN_CREATE 4
#define OPEN_TRUNC 8

struct user_time_block {
	u32 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 minute;
	u8 second;
	u8 reserved[2];
};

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

static int copy_user_path(u64 addr, char *dst, size_t size)
{
	u64 cr3 = read_cr3();
	size_t i;

	if (addr < USER_CODE_BASE || addr >= USER_REGION_END)
		return -EFAULT;
	for (i = 0; i < size; i++) {
		char c;

		if ((i == 0 || ((addr + i) & 0xfff) == 0) &&
		    !user_range_mapped(cr3, addr + i, 1))
			return -EFAULT;
		c = *(const char *)(uintptr_t)(addr + i);
		dst[i] = c;
		if (!c)
			return 0;
	}
	return -ENAMETOOLONG;
}

static long sys_time(u64 addr)
{
	struct rtc_time now;
	struct user_time_block block;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(block)))
		return -EFAULT;
	if (rtc_read(&now) < 0)
		return -EIO;
	memset(&block, 0, sizeof(block));
	block.year = now.year;
	block.month = now.month;
	block.day = now.day;
	block.hour = now.hour;
	block.minute = now.min;
	block.second = now.sec;
	memcpy((void *)(uintptr_t)addr, &block, sizeof(block));
	return 0;
}

static struct task_file *file_handle(struct task *task, u64 handle)
{
	if (handle >= TASK_FILE_MAX)
		return 0;
	if (!task->files[handle].inode)
		return 0;
	return &task->files[handle];
}

static long sys_file_open(struct task *task, u64 addr, u64 flags)
{
	char path[PATH_MAX];
	struct inode *inode;
	struct task_file *slot = 0;
	u64 cr3 = read_cr3();
	int ret;
	int i;

	if (flags & ~(u64)(OPEN_READ | OPEN_WRITE | OPEN_CREATE | OPEN_TRUNC))
		return -EINVAL;
	if (!(flags & (OPEN_READ | OPEN_WRITE)))
		flags |= OPEN_READ;
	if ((flags & OPEN_TRUNC) && !(flags & OPEN_WRITE))
		return -EINVAL;
	ret = copy_user_path(addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (path[0] != '/')
		return -EINVAL;

	write_cr3(kernel_cr3_save);
	inode = vfs_lookup_path(path, ramfs_root());
	if (inode) {
		if (!S_ISREG(inode->mode)) {
			ret = S_ISDIR(inode->mode) ? -EISDIR : -EINVAL;
			goto out;
		}
		if ((flags & OPEN_READ) &&
		    security_inode_permission(inode, MAY_READ) < 0) {
			ret = -EACCES;
			goto out;
		}
		if ((flags & OPEN_WRITE) &&
		    security_inode_permission(inode, MAY_WRITE) < 0) {
			ret = -EACCES;
			goto out;
		}
		if (flags & OPEN_TRUNC) {
			ret = vfs_truncate(inode, 0);
			if (ret < 0)
				goto out;
		}
	} else {
		if (!(flags & OPEN_CREATE)) {
			ret = -ENOENT;
			goto out;
		}
		inode = vfs_create_file(ramfs_root(), path);
		if (!inode) {
			ret = -EACCES;
			goto out;
		}
		if ((flags & OPEN_WRITE) &&
		    security_inode_permission(inode, MAY_WRITE) < 0) {
			ret = -EACCES;
			goto out;
		}
	}

	for (i = 0; i < TASK_FILE_MAX; i++) {
		if (!task->files[i].inode) {
			slot = &task->files[i];
			break;
		}
	}
	if (!slot) {
		ret = -ENOSPC;
		goto out;
	}
	slot->inode = inode;
	slot->flags = (u32)flags;
	slot->pos = 0;
	ret = i;

out:
	write_cr3(cr3);
	return ret;
}

static long sys_file_read(struct task *task, u64 handle, u64 addr, u64 len)
{
	struct task_file *file = file_handle(task, handle);
	char *kbuf = task->io_buf;
	u64 cr3 = read_cr3();
	u64 done = 0;

	if (!kbuf)
		return -EIO;
	if (!file || !(file->flags & OPEN_READ))
		return -EBADF;
	while (done < len) {
		u64 chunk = len - done;
		long n;

		if (chunk > USER_IO_MAX)
			chunk = USER_IO_MAX;
		if (!user_range_mapped(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		write_cr3(kernel_cr3_save);
		n = (long)vfs_read(file->inode, kbuf, (size_t)chunk,
				   file->pos);
		write_cr3(cr3);
		if (n < 0)
			return done ? (long)done : n;
		if (!n)
			break;
		memcpy((void *)(uintptr_t)(addr + done), kbuf, (size_t)n);
		file->pos += (u64)n;
		done += (u64)n;
		if ((u64)n < chunk)
			break;
	}
	return (long)done;
}

static long sys_file_write(struct task *task, u64 handle, u64 addr, u64 len)
{
	struct task_file *file = file_handle(task, handle);
	char *kbuf = task->io_buf;
	u64 cr3 = read_cr3();
	u64 done = 0;

	if (!kbuf)
		return -EIO;
	if (!file || !(file->flags & OPEN_WRITE))
		return -EBADF;
	while (done < len) {
		u64 chunk = len - done;
		long n;

		if (chunk > USER_IO_MAX)
			chunk = USER_IO_MAX;
		if (!user_range_mapped(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		memcpy(kbuf, (const void *)(uintptr_t)(addr + done),
		       (size_t)chunk);
		write_cr3(kernel_cr3_save);
		n = (long)vfs_write(file->inode, kbuf, (size_t)chunk,
				    file->pos);
		write_cr3(cr3);
		if (n < 0)
			return done ? (long)done : n;
		if (!n)
			break;
		file->pos += (u64)n;
		done += (u64)n;
		if ((u64)n < chunk)
			break;
	}
	return (long)done;
}

static long sys_file_close(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	file->inode = 0;
	file->flags = 0;
	file->pos = 0;
	return 0;
}

void do_syscall(struct pt_regs *regs)
{
	struct task *task = task_current();

	if (!task) {
		regs->rax = (u64)-1;
		return;
	}

	switch (regs->rax) {
	case SYS_EXIT:
		task_exit();
		return;

	case SYS_WRITE: {
		const char *buf = (const char *)(uintptr_t)regs->rdi;
		u64 len = regs->rsi;
		u64 addr = (u64)(uintptr_t)buf;
		u64 i;
		char *kbuf = task->io_buf;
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
		regs->rax = task->pid;
		return;

	case SYS_SLEEP:
		task_sleep_ms((u32)regs->rdi);
		regs->rax = 0;
		return;

	case SYS_TIME:
		regs->rax = (u64)sys_time(regs->rdi);
		return;

	case SYS_UPTIME:
		regs->rax = get_jiffies();
		return;

	case SYS_MEM_ALLOC:
		regs->rax = user_mem_alloc(regs->rdi);
		return;

	case SYS_FILE_OPEN:
		regs->rax = (u64)sys_file_open(task, regs->rdi, regs->rsi);
		return;

	case SYS_FILE_READ:
		regs->rax = (u64)sys_file_read(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_FILE_WRITE:
		regs->rax = (u64)sys_file_write(task, regs->rdi, regs->rsi,
						regs->rdx);
		return;

	case SYS_FILE_CLOSE:
		regs->rax = (u64)sys_file_close(task, regs->rdi);
		return;

	default:
		regs->rax = (u64)-1;
		return;
	}
}