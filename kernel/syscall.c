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

struct user_stat_block {
	u64 size;
	u32 mode;
	u32 uid;
	u32 gid;
	u32 reserved;
	u64 ino;
};

_Static_assert(sizeof(struct user_stat_block) == 32,
	       "stat layout must match include/ironos/syscall.h");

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

/*
 * Resolve a user path against task->cwd and collapse "." / ".." / repeated
 * slashes lexically.  VFS path walks take absolute paths.
 */
static int normalize_path(const struct task *task, const char *in, char *out,
			  size_t size)
{
	size_t olen = 0;
	const char *p;

	if (!in[0] || size < 2)
		return !in[0] ? -EINVAL : -ENAMETOOLONG;
	if (in[0] == '/') {
		out[0] = '/';
		out[1] = '\0';
		olen = 1;
		p = in;
	} else {
		size_t clen = strlen(task->cwd);

		if (!clen || task->cwd[0] != '/' || clen >= size)
			return -ENAMETOOLONG;
		memcpy(out, task->cwd, clen + 1);
		olen = clen;
		p = in;
	}

	while (*p) {
		const char *s;
		size_t len, need;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		s = p;
		while (*p && *p != '/')
			p++;
		len = (size_t)(p - s);
		if (len == 1 && s[0] == '.')
			continue;
		if (len == 2 && s[0] == '.' && s[1] == '.') {
			while (olen > 1) {
				olen--;
				if (out[olen] == '/') {
					if (!olen) {
						out[1] = '\0';
						olen = 1;
					} else {
						out[olen] = '\0';
					}
					break;
				}
			}
			continue;
		}
		if (len > NAME_MAX)
			return -ENAMETOOLONG;
		need = olen + (olen > 1 ? 1 : 0) + len + 1;
		if (need > size)
			return -ENAMETOOLONG;
		if (olen > 1)
			out[olen++] = '/';
		memcpy(out + olen, s, len);
		olen += len;
		out[olen] = '\0';
	}
	if (olen > 1 && out[olen - 1] == '/')
		out[--olen] = '\0';
	if (!olen) {
		out[0] = '/';
		out[1] = '\0';
	}
	return 0;
}

static int copy_normalized_path(struct task *task, u64 addr, char *out,
				size_t size)
{
	char raw[PATH_MAX];
	int ret;

	ret = copy_user_path(addr, raw, sizeof(raw));
	if (ret < 0)
		return ret;
	return normalize_path(task, raw, out, size);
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
	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;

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

static long sys_file_seek(struct task *task, u64 handle, s64 offset,
			  u64 whence)
{
	struct task_file *file = file_handle(task, handle);
	s64 base;
	s64 target;

	if (!file)
		return -EBADF;
	switch (whence) {
	case 0:
		base = 0;
		break;
	case 1:
		base = (s64)file->pos;
		break;
	case 2:
		base = (s64)file->inode->size;
		break;
	default:
		return -EINVAL;
	}
	if (offset > 0 && base > (s64)0x7fffffffffffffffLL - offset)
		return -EINVAL;
	target = base + offset;
	if (target < 0 || (u64)target > file->inode->size)
		return -EINVAL;
	file->pos = (u64)target;
	return (long)target;
}

static long sys_mkdir(struct task *task, u64 addr)
{
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	ret = vfs_mkdir(ramfs_root(), path);
	write_cr3(cr3);
	return ret;
}

static long sys_unlink(struct task *task, u64 addr)
{
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	ret = vfs_unlink(ramfs_root(), path);
	write_cr3(cr3);
	return ret;
}

static long sys_stat(struct task *task, u64 addr, u64 out_addr)
{
	struct user_stat_block block;
	struct inode *inode;
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	inode = vfs_lookup_path(path, ramfs_root());
	write_cr3(cr3);
	if (!inode)
		return -ENOENT;
	if (!user_range_mapped(cr3, out_addr, sizeof(block)))
		return -EFAULT;

	memset(&block, 0, sizeof(block));
	block.size = inode->size;
	block.mode = inode->mode;
	block.uid = inode->uid;
	block.gid = inode->gid;
	block.ino = inode->ino;
	memcpy((void *)(uintptr_t)out_addr, &block, sizeof(block));
	return 0;
}

struct readdir_ctx {
	u64 index;
	u64 seen;
	char *name;
	size_t size;
	int found;
};

static int readdir_collect(const char *name, void *arg)
{
	struct readdir_ctx *ctx = arg;

	if (ctx->seen == ctx->index) {
		size_t len = strlen(name);

		if (len + 1 > ctx->size)
			return -ENAMETOOLONG;
		memcpy(ctx->name, name, len + 1);
		ctx->found = 1;
		return -1;
	}
	ctx->seen++;
	return 0;
}

static long sys_readdir(struct task *task, u64 path_addr, u64 index,
			u64 name_addr, u64 size)
{
	char path[PATH_MAX];
	char name[NAME_MAX + 1];
	struct inode *dir;
	struct readdir_ctx ctx;
	u64 cr3 = read_cr3();
	size_t len;
	int ret;

	if (!size || size > NAME_MAX + 1)
		return -EINVAL;
	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	dir = vfs_lookup_path(path, ramfs_root());
	if (!dir || !S_ISDIR(dir->mode)) {
		ret = !dir ? -ENOENT : -ENOTDIR;
		write_cr3(cr3);
		return ret;
	}
	memset(&ctx, 0, sizeof(ctx));
	ctx.index = index;
	ctx.name = name;
	ctx.size = sizeof(name);
	ret = vfs_readdir(dir, readdir_collect, &ctx);
	write_cr3(cr3);
	if (!ctx.found) {
		if (ret < 0 && ret != -1)
			return ret;
		return 0;
	}
	len = strlen(name) + 1;
	if (len > size)
		return -ENAMETOOLONG;
	if (!user_range_mapped(cr3, name_addr, len))
		return -EFAULT;
	memcpy((void *)(uintptr_t)name_addr, name, len);
	return 1;
}

static long sys_chdir(struct task *task, u64 addr)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	inode = vfs_lookup_path(path, ramfs_root());
	write_cr3(cr3);
	if (!inode)
		return -ENOENT;
	if (!S_ISDIR(inode->mode))
		return -ENOTDIR;
	strcpy(task->cwd, path);
	return 0;
}

static long sys_getcwd(struct task *task, u64 addr, u64 size)
{
	u64 cr3 = read_cr3();
	size_t len = strlen(task->cwd) + 1;

	if (size < len)
		return -ENAMETOOLONG;
	if (!user_range_mapped(cr3, addr, len))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, task->cwd, len);
	return (long)len;
}

static long sys_rename(struct task *task, u64 old_addr, u64 new_addr)
{
	char oldpath[PATH_MAX];
	char newpath[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, old_addr, oldpath, sizeof(oldpath));
	if (ret < 0)
		return ret;
	ret = copy_normalized_path(task, new_addr, newpath, sizeof(newpath));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	ret = vfs_rename(ramfs_root(), oldpath, newpath);
	write_cr3(cr3);
	return ret;
}

static long sys_redirect(struct task *task, u64 path_addr, u64 flags)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	if (!path_addr) {
		task->out_inode = 0;
		task->out_pos = 0;
		return 0;
	}
	if (flags & ~(u64)(OPEN_WRITE | OPEN_CREATE | OPEN_TRUNC))
		return -EINVAL;
	if (!(flags & OPEN_WRITE))
		return -EINVAL;
	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	inode = vfs_lookup_path(path, ramfs_root());
	if (inode) {
		if (!S_ISREG(inode->mode)) {
			ret = S_ISDIR(inode->mode) ? -EISDIR : -EINVAL;
			goto out;
		}
		if (security_inode_permission(inode, MAY_WRITE) < 0) {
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
		if (security_inode_permission(inode, MAY_WRITE) < 0) {
			ret = -EACCES;
			goto out;
		}
	}
	task->out_inode = inode;
	task->out_pos = (flags & OPEN_TRUNC) ? 0 : inode->size;
	ret = 0;

out:
	write_cr3(cr3);
	return ret;
}

#define SPAWN_ARG_MAX 16
#define SPAWN_ARG_LEN 128

static long sys_spawn(struct task *task, u64 path_addr, u64 argv_addr)
{
	char path[PATH_MAX];
	char args[SPAWN_ARG_MAX][SPAWN_ARG_LEN];
	char *argv[SPAWN_ARG_MAX + 1];
	u64 cr3 = read_cr3();
	int argc = 0;
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (!path[0])
		return -EINVAL;
	if (argv_addr) {
		for (;;) {
			u64 ptr;

			if (argc > SPAWN_ARG_MAX)
				return -E2BIG;
			if (!user_range_mapped(cr3, argv_addr + (u64)argc * 8, 8))
				return -EFAULT;
			memcpy(&ptr, (void *)(uintptr_t)(argv_addr +
				       (u64)argc * 8), 8);
			if (!ptr)
				break;
			if (argc == SPAWN_ARG_MAX)
				return -E2BIG;
			ret = copy_user_path(ptr, args[argc], sizeof(args[argc]));
			if (ret < 0)
				return ret;
			argv[argc] = args[argc];
			argc++;
		}
	}
	argv[argc] = 0;

	write_cr3(kernel_cr3_save);
	ret = user_exec_waited(path, argc, argv, task->pid);
	write_cr3(cr3);
	return ret;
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
		task_exit_code((u32)regs->rdi);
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

		if (task->out_inode) {
			long n;

			write_cr3(kernel_cr3_save);
			n = (long)vfs_write(task->out_inode, kbuf,
					    (size_t)len, task->out_pos);
			write_cr3(user_cr3);
			if (n < 0) {
				regs->rax = (u64)n;
				return;
			}
			task->out_pos += (u64)n;
			regs->rax = (u64)n;
			return;
		}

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

	case SYS_FILE_SEEK:
		regs->rax = (u64)sys_file_seek(task, regs->rdi, (s64)regs->rsi,
					       regs->rdx);
		return;

	case SYS_UNLINK:
		regs->rax = (u64)sys_unlink(task, regs->rdi);
		return;

	case SYS_MKDIR:
		regs->rax = (u64)sys_mkdir(task, regs->rdi);
		return;

	case SYS_STAT:
		regs->rax = (u64)sys_stat(task, regs->rdi, regs->rsi);
		return;

	case SYS_READDIR:
		regs->rax = (u64)sys_readdir(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;

	case SYS_SPAWN:
		regs->rax = (u64)sys_spawn(task, regs->rdi, regs->rsi);
		return;

	case SYS_CHDIR:
		regs->rax = (u64)sys_chdir(task, regs->rdi);
		return;

	case SYS_GETCWD:
		regs->rax = (u64)sys_getcwd(task, regs->rdi, regs->rsi);
		return;

	case SYS_RENAME:
		regs->rax = (u64)sys_rename(task, regs->rdi, regs->rsi);
		return;

	case SYS_WAIT: {
		u32 code = 0;
		long pid = task_wait_child((u32)regs->rdi, &code);
		u64 cr3 = read_cr3();

		if (pid < 0) {
			regs->rax = (u64)pid;
			return;
		}
		if (regs->rsi) {
			if (!user_range_mapped(cr3, regs->rsi, sizeof(code)))
				pid = -EFAULT;
			else
				memcpy((void *)(uintptr_t)regs->rsi, &code,
				       sizeof(code));
		}
		regs->rax = (u64)pid;
		return;
	}

	case SYS_REDIRECT:
		regs->rax = (u64)sys_redirect(task, regs->rdi, regs->rsi);
		return;

	default:
		regs->rax = (u64)-1;
		return;
	}
}