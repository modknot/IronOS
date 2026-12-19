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
#include <kernel/pipe.h>
#include <kernel/printk.h>
#include <kernel/shell.h>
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

struct user_proc_block {
	u32 pid;
	u32 parent_pid;
	u32 state;
	u32 flags;
	char name[TASK_NAME_LEN];
};

_Static_assert(sizeof(struct user_stat_block) == 32,
	       "stat layout must match include/ironos/syscall.h");
_Static_assert(sizeof(struct user_proc_block) == 32,
	       "proc layout must match include/ironos/syscall.h");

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
	if (!task->files[handle].inode && !task->files[handle].pipe)
		return 0;
	return &task->files[handle];
}

static void task_file_clear(struct task_file *file)
{
	if (file->pipe)
		pipe_close(file->pipe, file->pipe_write);
	file->inode = 0;
	file->pipe = 0;
	file->pipe_write = 0;
	file->flags = 0;
	file->pos = 0;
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
		if (!task->files[i].inode && !task->files[i].pipe) {
			slot = &task->files[i];
			break;
		}
	}
	if (!slot) {
		ret = -ENOSPC;
		goto out;
	}
	slot->inode = inode;
	slot->pipe = 0;
	slot->pipe_write = 0;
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
	if (file->pipe) {
		if (file->pipe_write)
			return -EBADF;
		while (done < len) {
			u64 chunk = len - done;
			long n;

			if (chunk > USER_IO_MAX)
				chunk = USER_IO_MAX;
			if (!user_range_mapped(cr3, addr + done, chunk))
				return done ? (long)done : -EFAULT;
			n = pipe_read(file->pipe, kbuf, (u32)chunk);
			if (n < 0)
				return done ? (long)done : n;
			if (!n)
				break;
			memcpy((void *)(uintptr_t)(addr + done), kbuf, (size_t)n);
			done += (u64)n;
			if ((u64)n < chunk)
				break;
		}
		return (long)done;
	}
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
	if (file->pipe) {
		if (!file->pipe_write)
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
			n = pipe_write(file->pipe, kbuf, (u32)chunk);
			if (n < 0)
				return done ? (long)done : n;
			if (!n)
				return done ? (long)done : -EIO;
			done += (u64)n;
		}
		return (long)done;
	}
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
	task_file_clear(file);
	return 0;
}

static s64 sys_file_seek(struct task *task, u64 handle, s64 offset,
			 u64 whence)
{
	struct task_file *file = file_handle(task, handle);
	s64 base;
	s64 target;

	if (!file)
		return -EBADF;
	if (file->pipe)
		return -ESPIPE;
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

static long sys_rmdir(struct task *task, u64 addr)
{
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	write_cr3(kernel_cr3_save);
	ret = vfs_rmdir(ramfs_root(), path);
	write_cr3(cr3);
	return ret;
}

static long sys_pipe(struct task *task, u64 addr)
{
	int fds[2];
	int slots[2] = { -1, -1 };
	u64 cr3 = read_cr3();
	struct pipe *p;
	int i;
	int j;

	if (!user_range_mapped(cr3, addr, sizeof(fds)))
		return -EFAULT;
	for (i = 0, j = 0; i < TASK_FILE_MAX && j < 2; i++) {
		if (!task->files[i].inode && !task->files[i].pipe)
			slots[j++] = i;
	}
	if (j < 2)
		return -ENOSPC;
	p = pipe_create();
	if (!p)
		return -ENOMEM;
	task->files[slots[0]].inode = 0;
	task->files[slots[0]].pipe = p;
	task->files[slots[0]].pipe_write = 0;
	task->files[slots[0]].flags = OPEN_READ;
	task->files[slots[0]].pos = 0;
	task->files[slots[1]].inode = 0;
	task->files[slots[1]].pipe = p;
	task->files[slots[1]].pipe_write = 1;
	task->files[slots[1]].flags = OPEN_WRITE;
	task->files[slots[1]].pos = 0;
	fds[0] = slots[0];
	fds[1] = slots[1];
	memcpy((void *)(uintptr_t)addr, fds, sizeof(fds));
	return 0;
}

static long sys_dup2(struct task *task, u64 oldfd, u64 newfd)
{
	struct task_file *oldf;
	struct task_file *newf;

	if (oldfd >= TASK_FILE_MAX || newfd >= TASK_FILE_MAX)
		return -EBADF;
	oldf = file_handle(task, oldfd);
	if (!oldf)
		return -EBADF;
	if (oldfd == newfd)
		return (long)newfd;
	newf = &task->files[newfd];
	if (newf->inode || newf->pipe)
		task_file_clear(newf);
	*newf = *oldf;
	if (newf->pipe)
		pipe_dup(newf->pipe, newf->pipe_write);
	return (long)newfd;
}

static s64 sys_mmap(u64 addr, u64 length, u64 prot, u64 flags)
{
	u64 result;

	if (addr)
		return -ENOTSUP;
	if (prot & ~(u64)7)
		return -EINVAL;
	if (!(flags & 1))
		return -ENOTSUP;
	if (flags & ~(u64)3)
		return -EINVAL;
	result = user_mem_map(length, (u32)prot);
	return (s64)result;
}

static u64 sys_mmap_file(struct task *task, u64 fd, u64 length, u64 prot,
			 u64 flags)
{
	struct task_file *file = file_handle(task, fd);
	u64 saved;
	u64 addr;
	long ret;

	if (flags)
		return (u64)-EINVAL;
	if (!file || file->pipe || !file->inode)
		return (u64)-EBADF;
	if (!(file->flags & OPEN_READ) || !S_ISREG(file->inode->mode))
		return (u64)-EINVAL;
	if (prot & ~(u64)7)
		return (u64)-EINVAL;
	addr = user_mem_map(length, (u32)prot);
	if ((s64)addr < 0)
		return addr;
	saved = file->pos;
	file->pos = 0;
	ret = sys_file_read(task, fd, addr, length);
	file->pos = saved;
	return ret < 0 ? (u64)ret : addr;
}

static long sys_msync_file(struct task *task, u64 fd, u64 addr, u64 length,
			   u64 offset)
{
	struct task_file *file = file_handle(task, fd);
	u64 saved;
	long ret;

	if (!file || file->pipe || !file->inode)
		return -EBADF;
	if (!(file->flags & OPEN_WRITE) || !S_ISREG(file->inode->mode))
		return -EINVAL;
	saved = file->pos;
	file->pos = offset;
	ret = sys_file_write(task, fd, addr, length);
	file->pos = saved;
	return ret;
}

static long sys_procs(struct task *task, u64 addr, u64 max)
{
	struct user_proc_block blocks[32];
	struct task *t;
	u64 cr3 = read_cr3();
	size_t count = 0;
	size_t i;

	(void)task;
	if (max > 32)
		max = 32;
	if (!max)
		return 0;
	if (!user_range_mapped(cr3, addr,
			       max * sizeof(struct user_proc_block)))
		return -EFAULT;
	for (t = task_first(); t && count < max; t = task_next(t)) {
		memset(&blocks[count], 0, sizeof(blocks[count]));
		blocks[count].pid = t->pid;
		blocks[count].parent_pid = t->parent_pid;
		blocks[count].state = t->state;
		blocks[count].flags = t->flags;
		memcpy(blocks[count].name, t->name, TASK_NAME_LEN);
		blocks[count].name[TASK_NAME_LEN - 1] = '\0';
		count++;
	}
	if (count)
		memcpy((void *)(uintptr_t)addr, blocks,
		       count * sizeof(struct user_proc_block));
	return (long)count;
}

static long sys_kill(struct task *task, u64 pid, u64 sig)
{
	struct task *t;
	int ret = -ESRCH;

	if (sig > 31)
		return -EINVAL;
	for (t = task_first(); t; t = task_next(t)) {
		if (t->pid != pid)
			continue;
		if (task->cred.uid != 0 && task->cred.uid != t->cred.uid)
			return -EPERM;
		ret = task_signal((u32)pid, (u32)sig);
		break;
	}
	return ret;
}

static long sys_sigaction(struct task *task, u64 sig, u64 handler,
			  u64 restorer)
{
	return task_sigaction(task, (u32)sig, handler, restorer);
}

static long sys_console_read(struct task *task, u64 addr, u64 length)
{
	char kbuf[248];
	u64 cr3 = read_cr3();
	int n;
	size_t copy;

	if (!length)
		return 0;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	if (length > sizeof(kbuf))
		length = sizeof(kbuf);
	for (;;) {
		if (task->flags & TASK_FLAG_SIGNALED)
			return -EINTR;
		n = shell_fg_read(task->pid, kbuf, (size_t)length);
		if (n > 0)
			break;
		if (n < 0)
			return -EPERM;
		task_sleep_ms(5);
	}
	copy = (size_t)n;
	if (copy > length)
		copy = (size_t)length;
	if (!user_range_mapped(cr3, addr, copy))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, kbuf, copy);
	return (long)copy;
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

static void do_syscall_inner(struct pt_regs *regs)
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

	case SYS_RMDIR:
		regs->rax = (u64)sys_rmdir(task, regs->rdi);
		return;

	case SYS_PIPE:
		regs->rax = (u64)sys_pipe(task, regs->rdi);
		return;

	case SYS_DUP2:
		regs->rax = (u64)sys_dup2(task, regs->rdi, regs->rsi);
		return;

	case SYS_MMAP:
		regs->rax = (u64)sys_mmap(regs->rdi, regs->rsi,
					 regs->rdx, regs->r10);
		return;

	case SYS_PROCS:
		regs->rax = (u64)sys_procs(task, regs->rdi, regs->rsi);
		return;

	case SYS_KILL:
		regs->rax = (u64)sys_kill(task, regs->rdi, regs->rsi);
		return;

	case SYS_CONSOLE_READ:
		regs->rax = (u64)sys_console_read(task, regs->rdi, regs->rsi);
		return;

	case SYS_MMAP_FILE:
		regs->rax = (u64)sys_mmap_file(task, regs->rdi, regs->rsi,
					       regs->rdx, regs->r10);
		return;

	case SYS_MSYNC_FILE:
		regs->rax = (u64)sys_msync_file(task, regs->rdi, regs->rsi,
						regs->rdx, regs->r10);
		return;

	case SYS_SHM_OPEN:
		regs->rax = (u64)shm_open((u32)regs->rdi, (u32)regs->rsi);
		return;

	case SYS_SHM_MAP:
		regs->rax = shm_map((int)regs->rdi, (u32)regs->rsi);
		return;

	case SYS_SIGACTION:
		regs->rax = (u64)sys_sigaction(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_SIGRETURN:
		if (task_sigreturn(task, regs) < 0)
			regs->rax = (u64)-EINVAL;
		return;

	default:
		regs->rax = (u64)-1;
		return;
	}
}

void do_syscall(struct pt_regs *regs)
{
	struct task *task;

	do_syscall_inner(regs);
	task = task_current();
	if (task && (task->flags & TASK_FLAG_SIGNALED))
		task_exit_code(task->exit_code);
}