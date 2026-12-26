#include <kernel/mm.h>
#include <kernel/net.h>
/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Dispatcher. Runs on the task's kernel stack with the user page table
 * active; its PML4 shares the supervisor-only kernel direct map, so VFS,
 * driver and framebuffer paths need no CR3 switch.
 */

#include <asm/io.h>
#include <kernel/acpi.h>
#include <asm/ptrace.h>
#include <ironos/signal.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/pipe.h>
#include <kernel/authsys.h>
#include <kernel/audit.h>
#include <kernel/console.h>
#include <kernel/display.h>
#include <kernel/hda.h>
#include <kernel/input.h>
#include <kernel/locks.h>
#include <kernel/net_svc.h>
#include <kernel/printk.h>
#include <kernel/random.h>
#include <kernel/proc.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/syscall.h>
#include <kernel/sysinfo.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/tty.h>
#include <kernel/vmm.h>
#include <kernel/types.h>
#include <kernel/unix.h>

#define USER_IO_MAX 4096
#define USER_COPY_MAX (16U * 1024U * 1024U)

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
	char label[64];
};

struct user_proc_block {
	u32 pid;
	u32 parent_pid;
	u32 state;
	u32 flags;
	char name[TASK_NAME_LEN];
};

_Static_assert(sizeof(struct user_stat_block) == 96,
	       "stat layout must match include/ironos/syscall.h");
_Static_assert(sizeof(struct ironos_cred) == sizeof(struct security_cred),
	       "cred layout must match include/ironos/syscall.h");
_Static_assert(sizeof(struct user_proc_block) == 32,
	       "proc layout must match include/ironos/syscall.h");

u64 rust_vmm_translate(u64 space, u64 virt);

static int user_range_mapped_limit(u64 space, u64 addr, u64 len, u64 max)
{
	u64 end;
	u64 page;

	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    len > max || addr + len < addr ||
	    addr + len > USER_REGION_END)
		return 0;
	if (!len)
		return 1;

	end = addr + len - 1;
	for (page = addr & ~0xfffULL; page <= end; page += 0x1000) {
		if (!rust_vmm_translate(space, page)) {
			struct task *task = task_current();

			if (task && task->cr3 == space)
				(void)user_handle_page_fault(page);
		}
		if (!rust_vmm_translate(space, page))
			return 0;
	}
	return 1;
}

static int user_range_mapped(u64 space, u64 addr, u64 len)
{
	return user_range_mapped_limit(space, addr, len, USER_IO_MAX);
}

static int user_range_writable(u64 space, u64 addr, u64 len)
{
	u64 end;
	u64 page;

	if (!user_range_mapped_limit(space, addr, len, USER_COPY_MAX))
		return 0;
	if (!len)
		return 1;
	end = addr + len - 1;
	for (page = addr & ~0xfffULL; page <= end; page += 0x1000) {
		if (!rust_vmm_user_writable(space, page))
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

static s64 days_from_civil(int y, unsigned int m, unsigned int d)
{
	int era;
	unsigned int yoe;
	int doy;
	unsigned int doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = (unsigned int)(y - era * 400);
	doy = (153 * ((int)m + (m > 2 ? -3 : 9)) + 2) / 5 + (int)d - 1;
	doe = yoe * 365u + yoe / 4u - yoe / 100u + (unsigned int)doy;
	return (s64)era * 146097 + (s64)doe - 719468;
}

static long sys_clock_gettime(struct task *task, u64 clock, u64 addr)
{
	struct ironos_timespec ts;
	u64 cr3 = read_cr3();

	if (clock == IRONOS_CLOCK_REALTIME) {
		struct rtc_time now;
		s64 days;

		if (rtc_read(&now) < 0)
			return -EIO;
		days = days_from_civil(now.year, now.month, now.day);
		ts.tv_sec = days * 86400 + (s64)now.hour * 3600 +
			    (s64)now.min * 60 + now.sec;
		ts.tv_nsec = (s64)(get_jiffies() % 1000) * 1000000LL;
	} else if (clock == IRONOS_CLOCK_MONOTONIC) {
		u64 j = get_jiffies();

		ts.tv_sec = (s64)(j / 1000);
		ts.tv_nsec = (s64)(j % 1000) * 1000000LL;
	} else {
		return -EINVAL;
	}
	(void)task;
	if (!user_range_writable(cr3, addr, sizeof(ts)))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, &ts, sizeof(ts));
	return 0;
}

static long sys_getrandom(struct task *task, u64 addr, u64 len, u64 flags)
{
	u8 buf[256];
	u64 cr3 = read_cr3();
	u64 done = 0;

	(void)task;
	if (flags)
		return -EINVAL;
	if (len > (1ULL << 20))
		len = 1ULL << 20;
	while (done < len) {
		size_t chunk = (size_t)(len - done);

		if (chunk > sizeof(buf))
			chunk = sizeof(buf);
		if (!user_range_writable(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		random_bytes(buf, chunk);
		memcpy((void *)(uintptr_t)(addr + done), buf, chunk);
		done += chunk;
	}
	return (long)done;
}

static struct task_file *file_handle(struct task *task, u64 handle)
{
	if (handle >= TASK_FILE_MAX)
		return 0;
	if (!task->file_table->files[handle].inode && !task->file_table->files[handle].pipe)
		return 0;
	return &task->file_table->files[handle];
}

void task_file_pos_put(struct task_file_pos *pos)
{
	if (!pos)
		return;
	if (--pos->refs == 0)
		kfree(pos);
}

static struct task_file_pos *task_file_pos_new(u64 pos)
{
	struct task_file_pos *p = kmalloc(sizeof(*p));

	if (!p)
		return 0;
	p->refs = 1;
	p->pad = 0;
	p->pos = pos;
	return p;
}

static u64 task_file_pos_get(struct task_file *file)
{
	return file->pos_ref ? file->pos_ref->pos : 0;
}

static void task_file_pos_set(struct task_file *file, u64 pos)
{
	if (file->pos_ref)
		file->pos_ref->pos = pos;
}

static void task_file_clear(struct task_file *file)
{
	if (file->pipe)
		pipe_close(file->pipe, file->pipe_write);
	if (file->pos_ref)
		task_file_pos_put(file->pos_ref);
	file->inode = 0;
	file->pipe = 0;
	file->pipe_write = 0;
	file->flags = 0;
	file->pos_ref = 0;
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
		if (!task->file_table->files[i].inode && !task->file_table->files[i].pipe) {
			slot = &task->file_table->files[i];
			break;
		}
	}
	if (!slot) {
		ret = -ENOSPC;
		goto out;
	}
	slot->pos_ref = task_file_pos_new(0);
	if (!slot->pos_ref) {
		ret = -ENOMEM;
		goto out;
	}
	slot->inode = inode;
	slot->pipe = 0;
	slot->pipe_write = 0;
	slot->flags = (u32)flags;
	ret = i;

out:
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
	if (!len)
		return 0;
	if (!user_range_writable(cr3, addr, len))
		return -EFAULT;
	{
		long n = (long)vfs_read(file->inode, (void *)(uintptr_t)addr,
					(size_t)len, task_file_pos_get(file));

		if (n <= 0)
			return n;
		task_file_pos_set(file, task_file_pos_get(file) + (u64)n);
		return n;
	}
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
	if (!len)
		return 0;
	if (!user_range_mapped_limit(cr3, addr, len, USER_COPY_MAX))
		return -EFAULT;
	{
		long n = (long)vfs_write(file->inode,
					 (const void *)(uintptr_t)addr,
					 (size_t)len, task_file_pos_get(file));

		if (n <= 0)
			return n;
		task_file_pos_set(file, task_file_pos_get(file) + (u64)n);
		return n;
	}
}

static long sys_file_close(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->inode)
		vfs_lock_release_inode(file->inode, task->tgid);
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
		base = (s64)task_file_pos_get(file);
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
	task_file_pos_set(file, (u64)target);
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
	ret = vfs_mkdir(ramfs_root(), path);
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
	ret = vfs_unlink(ramfs_root(), path);
	return ret;
}

static long sys_fsync(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->pipe)
		return 0;
	return vfs_fsync(file->inode);
}

static long sys_sync(void)
{
	return vfs_fsync(NULL);
}

static long sys_statfs(struct task *task, u64 addr, u64 out_addr)
{
	struct vfs_statfs info;
	struct {
		u64 block_size;
		u64 total_blocks;
		u64 free_blocks;
		u32 fs_type;
		u32 reserved;
	} block;
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (!user_range_writable(cr3, out_addr, sizeof(block)))
		return -EFAULT;
	ret = vfs_statfs_path(path, &info);
	if (ret < 0)
		return ret;
	memset(&block, 0, sizeof(block));
	block.block_size = info.block_size;
	block.total_blocks = info.total_blocks;
	block.free_blocks = info.free_blocks;
	block.fs_type = info.fs_type;
	memcpy((void *)(uintptr_t)out_addr, &block, sizeof(block));
	return 0;
}

static long sys_stat_common(struct task *task, u64 addr, u64 out_addr,
			    int follow)
{
	struct user_stat_block block;
	struct inode *inode;
	char path[PATH_MAX];
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	inode = follow ? vfs_lookup_path(path, ramfs_root()) :
		vfs_lookup_path_nofollow(path, ramfs_root());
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
	strncpy(block.label, inode->label, sizeof(block.label) - 1);
	memcpy((void *)(uintptr_t)out_addr, &block, sizeof(block));
	return 0;
}

static long sys_stat(struct task *task, u64 addr, u64 out_addr)
{
	return sys_stat_common(task, addr, out_addr, 1);
}

static long sys_lstat(struct task *task, u64 addr, u64 out_addr)
{
	return sys_stat_common(task, addr, out_addr, 0);
}

static long sys_symlink(struct task *task, u64 target_addr, u64 link_addr)
{
	char target[PATH_MAX];
	char linkpath[PATH_MAX];
	int ret;

	ret = copy_user_path(target_addr, target, sizeof(target));
	if (ret < 0)
		return ret;
	if (!target[0])
		return -EINVAL;
	ret = copy_normalized_path(task, link_addr, linkpath, sizeof(linkpath));
	if (ret < 0)
		return ret;
	return vfs_symlink(ramfs_root(), linkpath, target);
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
	dir = vfs_lookup_path(path, ramfs_root());
	if (!dir || !S_ISDIR(dir->mode)) {
		ret = !dir ? -ENOENT : -ENOTDIR;
		return ret;
	}
	memset(&ctx, 0, sizeof(ctx));
	ctx.index = index;
	ctx.name = name;
	ctx.size = sizeof(name);
	ret = vfs_readdir(dir, readdir_collect, &ctx);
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
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode)
		return -ENOENT;
	if (!S_ISDIR(inode->mode))
		return -ENOTDIR;
	strcpy(task->cwd, path);
	return 0;
}

static long sys_readlink(struct task *task, u64 path_addr, u64 buf_addr,
			 u64 size)
{
	char path[PATH_MAX];
	char target[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	ssize_t len;
	int ret;
	size_t copy;

	if (size > PATH_MAX)
		size = PATH_MAX;
	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path_nofollow(path, ramfs_root());
	if (!inode)
		return -ENOENT;
	len = vfs_readlink(inode, target, sizeof(target));
	if (len < 0)
		return len;
	copy = (size_t)len < size ? (size_t)len : size;
	if (copy && !user_range_mapped(cr3, buf_addr, copy))
		return -EFAULT;
	if (copy)
		memcpy((void *)(uintptr_t)buf_addr, target, copy);
	return (long)copy;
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
	ret = vfs_rename(ramfs_root(), oldpath, newpath);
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
	ret = vfs_rmdir(ramfs_root(), path);
	return ret;
}

static long sys_get_affinity(u64 pid, u64 out_addr)
{
	u64 mask = 0;
	u64 cr3 = read_cr3();
	long ret;

	if (!user_range_mapped(cr3, out_addr, sizeof(mask)))
		return -EFAULT;
	ret = task_get_affinity((u32)pid, &mask);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, &mask, sizeof(mask));
	return 0;
}

static long sys_set_affinity(u64 pid, u64 mask)
{
	return task_set_affinity((u32)pid, mask);
}

static long sys_unix_listen(struct task *task, u64 addr, u64 backlog)
{
	char path[PATH_MAX];
	long ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	return unix_listen_open(path, (int)backlog);
}

static long sys_unix_connect(struct task *task, u64 addr, u64 out_addr)
{
	char path[PATH_MAX];
	int fds[2];
	u64 cr3 = read_cr3();
	long ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (!user_range_mapped(cr3, out_addr, sizeof(fds)))
		return -EFAULT;
	ret = unix_connect(task, path, fds);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, fds, sizeof(fds));
	return 0;
}

static long sys_unix_accept(struct task *task, u64 listener, u64 out_addr)
{
	int fds[2];
	u64 cr3 = read_cr3();
	long ret;

	if (!user_range_mapped(cr3, out_addr, sizeof(fds)))
		return -EFAULT;
	ret = unix_accept(task, (long)listener, fds);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, fds, sizeof(fds));
	return 0;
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
		if (!task->file_table->files[i].inode && !task->file_table->files[i].pipe)
			slots[j++] = i;
	}
	if (j < 2)
		return -ENOSPC;
	p = pipe_create();
	if (!p)
		return -ENOMEM;
	task->file_table->files[slots[0]].inode = 0;
	task->file_table->files[slots[0]].pipe = p;
	task->file_table->files[slots[0]].pipe_write = 0;
	task->file_table->files[slots[0]].flags = OPEN_READ;
	task->file_table->files[slots[0]].pos_ref = 0;
	task->file_table->files[slots[1]].inode = 0;
	task->file_table->files[slots[1]].pipe = p;
	task->file_table->files[slots[1]].pipe_write = 1;
	task->file_table->files[slots[1]].flags = OPEN_WRITE;
	task->file_table->files[slots[1]].pos_ref = 0;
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
	newf = &task->file_table->files[newfd];
	if (newf->inode || newf->pipe)
		task_file_clear(newf);
	*newf = *oldf;
	if (newf->pipe)
		pipe_dup(newf->pipe, newf->pipe_write);
	if (newf->pos_ref)
		newf->pos_ref->refs++;
	return (long)newfd;
}

static long sys_fstat(struct task *task, u64 handle, u64 out_addr)
{
	struct user_stat_block block;
	struct task_file *file;
	struct inode *inode;
	u64 cr3 = read_cr3();

	file = file_handle(task, handle);
	if (!file)
		return -EBADF;
	if (!user_range_mapped(cr3, out_addr, sizeof(block)))
		return -EFAULT;
	memset(&block, 0, sizeof(block));
	inode = file->inode;
	if (inode) {
		block.size = inode->size;
		block.mode = inode->mode;
		block.uid = inode->uid;
		block.gid = inode->gid;
		block.ino = inode->ino;
		strncpy(block.label, inode->label, sizeof(block.label) - 1);
	} else {
		block.mode = 0010000;
	}
	memcpy((void *)(uintptr_t)out_addr, &block, sizeof(block));
	return 0;
}

static long sys_dup(struct task *task, u64 oldfd)
{
	struct task_file *oldf;
	int i;

	oldf = file_handle(task, oldfd);
	if (!oldf)
		return -EBADF;
	for (i = 0; i < TASK_FILE_MAX; i++) {
		struct task_file *slot = &task->file_table->files[i];

		if (slot->inode || slot->pipe)
			continue;
		*slot = *oldf;
		if (slot->pipe)
			pipe_dup(slot->pipe, slot->pipe_write);
		if (slot->pos_ref)
			slot->pos_ref->refs++;
		return i;
	}
	return -ENOSPC;
}

static s64 sys_mmap(u64 addr, u64 length, u64 prot, u64 flags)
{
	u64 result;

	if (!length || (prot & ~(u64)7))
		return -EINVAL;
	if (!(flags & 1))
		return -ENOTSUP;
	if (flags & ~(u64)7)
		return -EINVAL;
	if (flags & 4) {
		if (!addr)
			return -EINVAL;
		result = user_mem_map_at(addr, length, (u32)prot);
		return (s64)result;
	}
	if (addr)
		return -ENOTSUP;
	result = user_mem_map(length, (u32)prot);
	return (s64)result;
}

static long sys_mprotect(u64 addr, u64 length, u64 prot)
{
	if (prot & ~(u64)7)
		return -EINVAL;
	return user_mem_protect(addr, length, (u32)prot);
}

static long sys_munmap(u64 addr, u64 length)
{
	return user_mem_unmap(addr, length);
}

__attribute__((noreturn)) static void sys_exit_futex(struct task *task,
						    u64 done_addr, u64 code)
{
	u64 key = 0;

	if (done_addr && !(done_addr & 3) &&
	    user_range_mapped(task->cr3, done_addr, sizeof(u32))) {
		key = rust_vmm_translate(task->cr3, done_addr);
		if (key)
			*(volatile u32 *)(uintptr_t)key = 1;
	}
	task_exit_code_futex((u32)code, key);
}

static long sys_futex(struct task *task, u64 uaddr, u64 op, u64 val,
		      u64 timeout_ms)
{
	u64 key;
	u32 kind = (u32)op & 0x7f;

	if (uaddr & 3)
		return -EINVAL;
	if (!user_range_mapped(task->cr3, uaddr, sizeof(u32)))
		return -EFAULT;
	key = rust_vmm_translate(task->cr3, uaddr);
	if (!key)
		return -EFAULT;
	if (kind == 0)
		return task_futex_wait(key, (u32)val, timeout_ms);
	if (kind == 1)
		return task_futex_wake(key, (u32)val);
	return -ENOSYS;
}

static u64 sys_mmap_file_at(struct task *task, u64 fd, u64 length, u64 prot,
			    u64 offset)
{
	struct task_file *file = file_handle(task, fd);
	u64 saved;
	u64 addr;
	long ret;

	if (!file || file->pipe || !file->inode)
		return (u64)-EBADF;
	if (!(file->flags & OPEN_READ) || !S_ISREG(file->inode->mode))
		return (u64)-EINVAL;
	if (prot & ~(u64)7)
		return (u64)-EINVAL;
	if (!length || (offset & (PAGE_SIZE - 1)))
		return (u64)-EINVAL;
	addr = user_mem_map(length, (u32)prot | 2);
	if ((s64)addr < 0)
		return addr;
	saved = task_file_pos_get(file);
	task_file_pos_set(file, (long)offset);
	ret = sys_file_read(task, fd, addr, length);
	task_file_pos_set(file, saved);
	if (ret < 0)
		return (u64)ret;
	if (!(prot & 2) && user_mem_protect(addr, length, (u32)prot) < 0)
		return (u64)-ENOMEM;
	return addr;
}

static u64 sys_mmap_file(struct task *task, u64 fd, u64 length, u64 prot,
			 u64 flags)
{
	if (flags)
		return (u64)-EINVAL;
	return sys_mmap_file_at(task, fd, length, prot, 0);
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
	saved = task_file_pos_get(file);
	task_file_pos_set(file, offset);
	ret = sys_file_write(task, fd, addr, length);
	task_file_pos_set(file, saved);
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
		if (t->tgid != pid)
			continue;
		if (task->cred.uid != 0 && task->cred.uid != t->cred.uid)
			return -EPERM;
		ret = task_signal_tgid((u32)pid, (u32)sig);
		break;
	}
	return ret;
}

static long sys_tkill(struct task *task, u64 tid, u64 sig)
{
	struct task *t;
	int ret = -ESRCH;

	if (sig > 31)
		return -EINVAL;
	for (t = task_first(); t; t = task_next(t)) {
		if (t->pid != tid)
			continue;
		if (task->cred.uid != 0 && task->cred.uid != t->cred.uid)
			return -EPERM;
		ret = task_signal((u32)tid, (u32)sig);
		break;
	}
	return ret;
}

static long sys_sigaction(struct task *task, u64 sig, u64 handler,
			  u64 restorer)
{
	return task_sigaction(task, (u32)sig, handler, restorer);
}

static long sys_rt_sigaction(struct task *task, u64 sig, u64 handler,
			     u64 restorer, u64 flags)
{
	if (flags & ~(u64)(IRONOS_SA_SIGINFO | IRONOS_SA_ONSTACK |
			   IRONOS_SA_RESTART | IRONOS_SA_NODEFER))
		return -EINVAL;
	return task_rt_sigaction(task, (u32)sig, handler, restorer,
				 (u32)flags);
}

static long sys_sigprocmask(struct task *task, u64 how, u64 set_addr,
			    u64 old_addr)
{
	u64 cr3 = read_cr3();
	u32 old = task->sig_blocked;
	u32 set = 0;
	u32 mask;
	u32 next;

	if (how != IRONOS_SIG_BLOCK && how != IRONOS_SIG_UNBLOCK &&
	    how != IRONOS_SIG_SETMASK)
		return -EINVAL;
	if (set_addr) {
		if (!user_range_mapped(cr3, set_addr, sizeof(set)))
			return -EFAULT;
		memcpy(&set, (const void *)(uintptr_t)set_addr, sizeof(set));
	}
	if (old_addr) {
		if (!user_range_writable(cr3, old_addr, sizeof(old)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)old_addr, &old, sizeof(old));
	}
	if (!set_addr)
		return 0;
	mask = set & 0x7ffffffeU & ~(1U << IRONOS_SIGKILL);
	if (how == IRONOS_SIG_BLOCK)
		next = old | mask;
	else if (how == IRONOS_SIG_UNBLOCK)
		next = old & ~mask;
	else
		next = mask;
	task->sig_blocked = next;
	return 0;
}

static long sys_sigaltstack(struct task *task, u64 ss_addr, u64 old_addr)
{
	struct ironos_stack ss;
	struct ironos_stack old;
	u64 cr3 = read_cr3();
	u64 sp;
	u64 size;
	u64 page;

	memset(&old, 0, sizeof(old));
	if (!task->sig_alt_sp) {
		old.ss_flags = IRONOS_SS_DISABLE;
	} else {
		old.ss_sp = (void *)(uintptr_t)task->sig_alt_sp;
		old.ss_size = task->sig_alt_size;
		old.ss_flags = task->sig_alt_flags & IRONOS_SS_ONSTACK;
	}
	if (old_addr) {
		if (!user_range_writable(cr3, old_addr, sizeof(old)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)old_addr, &old, sizeof(old));
	}
	if (!ss_addr)
		return 0;
	if (task->sig_alt_flags & IRONOS_SS_ONSTACK)
		return -EPERM;
	if (!user_range_mapped(cr3, ss_addr, sizeof(ss)))
		return -EFAULT;
	memcpy(&ss, (const void *)(uintptr_t)ss_addr, sizeof(ss));
	if (ss.ss_flags == IRONOS_SS_DISABLE) {
		task->sig_alt_sp = 0;
		task->sig_alt_size = 0;
		task->sig_alt_flags = IRONOS_SS_DISABLE;
		return 0;
	}
	if (ss.ss_flags != 0 || !ss.ss_sp || ss.ss_size < 2048)
		return -EINVAL;
	sp = (u64)(uintptr_t)ss.ss_sp;
	size = ss.ss_size;
	if (sp < USER_CODE_BASE || sp + size < sp ||
	    sp + size > USER_REGION_END)
		return -ENOMEM;
	for (page = sp & ~0xfffULL; page < sp + size; page += 4096) {
		if (!user_range_mapped(cr3, page, 1))
			return -ENOMEM;
	}
	task->sig_alt_sp = sp;
	task->sig_alt_size = size;
	task->sig_alt_flags = 0;
	return 0;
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
	if (task->stdio.in_inode) {
		n = (int)vfs_read(task->stdio.in_inode, kbuf,
				  (size_t)length, task->stdio.in_pos);
		if (n > 0)
			task->stdio.in_pos += (u64)n;
		if (n <= 0)
			return n < 0 ? n : 0;
	} else if (task->stdio.stdin_pipe) {
		n = (int)pipe_read(task->stdio.stdin_pipe, kbuf,
				   (u32)length);
		if (n <= 0)
			return n;
	} else {
		for (;;) {
			u32 fg;

			if (task->flags & TASK_FLAG_SIGNALED)
				return -EINTR;
			fg = tty_get_fg();
			if (!fg) {
				tty_set_fg(task->tgid);
				fg = task->tgid;
			}
			if (fg != task->tgid)
				return -EPERM;
			n = tty_poll_raw(kbuf, (size_t)length);
			if (n > 0)
				break;
			task_sleep_ms(5);
		}
	}
	copy = (size_t)n;
	if (copy > length)
		copy = (size_t)length;
	if (!user_range_mapped(cr3, addr, copy))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, kbuf, copy);
	return (long)copy;
}

static long sys_console_poll(struct task *task, u64 addr, u64 length)
{
	char kbuf[248];
	u64 cr3 = read_cr3();
	int n;

	(void)task;
	if (!length)
		return 0;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	if (length > sizeof(kbuf))
		length = sizeof(kbuf);
	n = tty_poll_raw(kbuf, (size_t)length);
	if (n <= 0)
		return n;
	if (!user_range_mapped(cr3, addr, (u64)n))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, kbuf, (size_t)n);
	return (long)n;
}

static long sys_trywait(u64 pid, u64 code_addr)
{
	u32 code = 0;
	u64 cr3 = read_cr3();
	long r = task_try_wait_child((u32)pid, &code);

	if (r > 0 && code_addr) {
		if (!user_range_mapped(cr3, code_addr, sizeof(code)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)code_addr, &code, sizeof(code));
	}
	return r;
}

static long sys_tty_set_fg(u64 pid)
{
	tty_set_fg((u32)pid);
	return 0;
}

static long sys_tty_set_login(u64 addr)
{
	char name[64];

	if (!addr) {
		tty_set_login(NULL);
		return 0;
	}
	if (copy_user_path(addr, name, sizeof(name)) < 0)
		return -EFAULT;
	tty_set_login(name);
	return 0;
}

static long sys_tty_feed(u64 c)
{
	tty_input_char((int)c);
	return 0;
}

static long sys_tty_enable(u64 enabled)
{
	tty_set_enabled((int)enabled);
	return 0;
}

static long sys_input_poll(u64 addr, u64 max)
{
	struct ironos_input_event events[64];
	u64 cr3 = read_cr3();
	int n;

	if (max > ARRAY_SIZE(events))
		max = ARRAY_SIZE(events);
	if (max && !user_range_mapped(cr3, addr,
				      max * sizeof(struct ironos_input_event)))
		return -EFAULT;
	n = input_poll(events, (size_t)max);
	if (n > 0)
		memcpy((void *)(uintptr_t)addr, events,
		       (size_t)n * sizeof(struct ironos_input_event));
	return n;
}

static long sys_input_wait(u64 addr, u64 max, u64 timeout_ms)
{
	struct ironos_input_event events[64];
	u64 cr3 = read_cr3();
	u64 deadline = 0;
	int n;

	if (!max)
		return 0;
	if (max > ARRAY_SIZE(events))
		max = ARRAY_SIZE(events);
	if (!user_range_writable(cr3, addr,
				 max * sizeof(struct ironos_input_event)))
		return -EFAULT;
	if (timeout_ms) {
		if (timeout_ms > 600000)
			timeout_ms = 600000;
		deadline = get_jiffies() + timeout_ms;
	}
	n = input_poll(events, (size_t)max);
	if (!n) {
		if (deadline && get_jiffies() >= deadline)
			return 0;
		task_wait_input(deadline);
		n = input_poll(events, (size_t)max);
	}
	if (n <= 0)
		return 0;
	memcpy((void *)(uintptr_t)addr, events,
	       (size_t)n * sizeof(struct ironos_input_event));
	return n;
}

static long sys_setnice(u32 pid, s64 value)
{
	struct task *task = task_current();

	if (value < -20 || value > 19)
		return -EINVAL;
	if (!task || !security_has_cap(CAP_SETUID)) {
		if (!task || pid != task->pid)
			return -EPERM;
		if (value < task->nice)
			return -EPERM;
	}
	return task_set_nice(pid, (int)value);
}

static long sys_console_generation(void)
{
	return (long)console_generation_get();
}

static long sys_display_info(u64 addr)
{
	struct ironos_display info;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(info)))
		return -EFAULT;
	if (display_info(&info) < 0)
		return -ENODEV;
	memcpy((void *)(uintptr_t)addr, &info, sizeof(info));
	return 0;
}

static s64 sys_display_map(void)
{
	void *map = display_map_user();

	if ((s64)(uintptr_t)map < 0)
		return -ENODEV;
	return (s64)(uintptr_t)map;
}

static long sys_auth_status(void)
{
	u64 cr3 = read_cr3();
	long ret;

	ret = authsys_status();
	return ret;
}

static long sys_auth_root_setup(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_root_setup(pw);
	return ret;
}

static long sys_auth_login(u64 name_addr, u64 pw_addr)
{
	char name[64];
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0 ||
	    copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_login(name, pw);
	return ret;
}

static long sys_auth_whoami(u64 addr, u64 size)
{
	char name[64];
	u64 cr3 = read_cr3();
	int ret;

	if (!size || size > sizeof(name))
		size = sizeof(name);
	ret = authsys_whoami(name, (size_t)size);
	if (ret < 0)
		return ret;
	if (!user_range_mapped(cr3, addr, strlen(name) + 1))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, name, strlen(name) + 1);
	return 0;
}

static long sys_auth_verify_current(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_verify_current(pw);
	return ret;
}

static long sys_auth_add_user(u64 name_addr, u64 pw_addr)
{
	char name[64];
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0 ||
	    copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_add_user(name, pw);
	return ret;
}

static long sys_auth_del_user(u64 name_addr)
{
	char name[64];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0)
		return -EFAULT;
	ret = authsys_del_user(name);
	return ret;
}

static long sys_auth_passwd(u64 name_addr, u64 old_addr, u64 new_addr)
{
	char name[64];
	char oldpw[128];
	char newpw[128];

	if (name_addr) {
		if (copy_user_path(name_addr, name, sizeof(name)) < 0)
			return -EFAULT;
	} else {
		name[0] = '\0';
	}
	if (copy_user_path(old_addr, oldpw, sizeof(oldpw)) < 0 ||
	    copy_user_path(new_addr, newpw, sizeof(newpw)) < 0)
		return -EFAULT;
	{
		u64 cr3 = read_cr3();
		long ret;

		ret = authsys_passwd(name, oldpw, newpw);
		return ret;
	}
}

static long sys_auth_escalate(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_escalate(pw);
	return ret;
}

static long sys_getcred(u64 addr)
{
	struct ironos_cred cred;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(cred)))
		return -EFAULT;
	memset(&cred, 0, sizeof(cred));
	if (authsys_getcred(&cred) < 0)
		return -ENOENT;
	memcpy((void *)(uintptr_t)addr, &cred, sizeof(cred));
	return 0;
}

static long sys_setcred(u64 addr)
{
	struct ironos_cred cred;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(cred)))
		return -EFAULT;
	memcpy(&cred, (const void *)(uintptr_t)addr, sizeof(cred));
	return authsys_setcred(&cred);
}

static long sys_umask(struct task *task, u64 mask)
{
	if (mask != 0xffffffffULL && mask <= 0777)
		task->umask = (u16)mask;
	return (long)(task->umask & 0777);
}

static long sys_chmod(struct task *task, u64 path_addr, u64 mode)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (mode > 07777)
		return -EINVAL;
	inode = vfs_lookup_path(path, ramfs_root());
	ret = inode ? vfs_chmod(inode, (u16)mode) : -ENOENT;
	return ret;
}

static long sys_chown(struct task *task, u64 path_addr, u64 uid, u64 gid)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode) {
		ret = -ENOENT;
	} else {
		if (gid > 0xffffffffULL)
			gid = inode->gid;
		ret = vfs_chown(inode, (u32)uid, (u32)gid);
	}
	return ret;
}

static long sys_setlabel(struct task *task, u64 path_addr, u64 label_addr)
{
	char path[PATH_MAX];
	char label[64];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	ret = copy_user_path(label_addr, label, sizeof(label));
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path(path, ramfs_root());
	ret = inode ? vfs_set_label(inode, label) : -ENOENT;
	return ret;
}

static long sys_settime(struct task *task, u64 unix_seconds)
{
	if (!task || task->cred.uid != 0 || !security_has_cap(CAP_SYS_TIME))
		return -EPERM;
	if (unix_seconds < 946684800ULL || unix_seconds > 4102444800ULL)
		return -EINVAL;
	if (rtc_set_unix(unix_seconds) < 0)
		return -EIO;
	audit_log(AUDIT_POWER, 0, task->pid, 0, "clock set");
	return 0;
}

static long sys_power(struct task *task, u64 how)
{
	if (task->cred.uid != 0)
		return -EPERM;
	audit_log(AUDIT_POWER, security_current_cred() ? security_current_cred()->uid : 0,
		  task_current()->pid, 0,
		  how == IRONOS_POWER_REBOOT ? "reboot" :"poweroff");
	if (how == IRONOS_POWER_REBOOT) {
		if (acpi_reboot() < 0)
			outb(0xfe, 0x64);
	} else if (how == IRONOS_POWER_OFF) {
		if (acpi_poweroff() < 0)
			outw(0x3400, 0x604);
	} else if (how == IRONOS_POWER_SLEEP) {
		acpi_s3_sleep();
	} else {
		return -EINVAL;
	}
	for (;;)
		__asm__ volatile("cli; hlt");
}

static long sys_sysinfo(struct task *task, u64 op, u64 arg, u64 addr, u64 size)
{
	u64 cr3 = read_cr3();
	char *kbuf;
	long ret;

	(void)task;
	if (op == IRONOS_SYSINFO_SUMMARY) {
		struct ironos_sysinfo info;

		if (!user_range_mapped(cr3, addr, sizeof(info)))
			return -EFAULT;
		sysinfo_fill(&info);
		memcpy((void *)(uintptr_t)addr, &info, sizeof(info));
		return 0;
	}
	if (op == IRONOS_SYSINFO_CONSOLE_COUNT)
		return console_vt_count();
	if (op == IRONOS_SYSINFO_CONSOLE_LINE) {
		const char *line = console_vt_line((int)arg);
		size_t len;

		if (!size)
			return 0;
		len = strlen(line) + 1;
		if (len > size)
			len = (size_t)size;
		if (!user_range_mapped(cr3, addr, len))
			return -EFAULT;
		memcpy((void *)(uintptr_t)addr, line, len);
		((char *)(uintptr_t)addr)[len - 1] = '\0';
		return (long)(len - 1);
	}
	if (op != IRONOS_SYSINFO_TEXT)
		return -EINVAL;
	if (!addr || !size)
		return -EINVAL;
	if (size > IRONOS_SYSCTL_TEXT_MAX)
		size = IRONOS_SYSCTL_TEXT_MAX;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	kbuf = kmalloc(IRONOS_SYSCTL_TEXT_MAX);
	if (!kbuf)
		return -ENOMEM;
	memset(kbuf, 0, IRONOS_SYSCTL_TEXT_MAX);
	ret = sysinfo_text(arg, 0, kbuf, (size_t)size);
	if (ret < 0) {
		kfree(kbuf);
		return ret;
	}
	if ((u64)ret > size)
		ret = (long)size;
	if (ret > 0) {
		if (!user_range_mapped(cr3, addr, (u64)ret)) {
			kfree(kbuf);
			return -EFAULT;
		}
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)ret);
	}
	kfree(kbuf);
	return ret;
}

static const char *netcmd_name(u64 op)
{
	switch (op) {
	case IRONOS_NETCMD_DHCP:
		return "dhcp";
	case IRONOS_NETCMD_PING:
		return "ping";
	case IRONOS_NETCMD_UDP:
		return "udp";
	case IRONOS_NETCMD_TCP:
		return "tcp";
	case IRONOS_NETCMD_DNS:
		return "dns";
	case IRONOS_NETCMD_ROUTE:
		return "route";
	case IRONOS_NETCMD_FW:
		return "fw";
	case IRONOS_NETCMD_TCPSTREAM:
		return "tcpstream";
	case IRONOS_NETCMD_NTP:
		return "ntp";
	default:
		return 0;
	}
}

static inline void net_wait_irq_on(void)
{
	__asm__ volatile("sti" ::: "memory");
}

static inline void net_wait_irq_off(void)
{
	__asm__ volatile("cli" ::: "memory");
}

static long sys_net_cmd(struct task *task, u64 op, u64 in_addr, u64 out_addr,
			u64 outlen)
{
	char arg[512];
	char out[2048];
	const char *name = netcmd_name(op);
	u64 cr3 = read_cr3();
	int ret;
	size_t len;

	if (!name)
		return -EINVAL;
	arg[0] = '\0';
	if (in_addr && copy_user_path(in_addr, arg, sizeof(arg)) < 0)
		return -EFAULT;
	if ((!strcmp(name, "dhcp") ||
	     (!strcmp(name, "fw") && strncmp(arg, "list", 4) &&
	      strncmp(arg, "conn", 4))) &&
	    !security_has_cap(CAP_NET_ADMIN))
		return -EPERM;
	if (!strcmp(name, "ntp") && !security_has_cap(CAP_SYS_TIME))
		return -EPERM;
	(void)task;
	memset(out, 0, sizeof(out));
	if (outlen > sizeof(out))
		outlen = sizeof(out);
	net_wait_irq_on();
	ret = netcmd_dispatch(name, arg, out, (size_t)outlen);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	len = strlen(out);
	if (len && out_addr) {
		if (len + 1 > outlen)
			len = (size_t)outlen - 1;
		if (!user_range_mapped(cr3, out_addr, len + 1))
			return -EFAULT;
		memcpy((void *)(uintptr_t)out_addr, out, len);
		((char *)(uintptr_t)out_addr)[len] = '\0';
	}
	return 0;
}

static long sys_hda_cmd(u64 op, u64 arg)
{
	u64 cr3 = read_cr3();
	long ret;

	switch (op) {
	case IRONOS_HDA_INFO:
		hda_print();
		ret = 0;
		break;
	case IRONOS_HDA_BEEP:
		if (!hda_ready())
			ret = -ENODEV;
		else {
			if (arg > 5000)
				arg = 5000;
			ret = hda_beep((u32)arg);
		}
		break;
	case IRONOS_HDA_VOLUME:
		ret = hda_volume();
		break;
	case IRONOS_HDA_SET_VOLUME:
		ret = arg > 100 ? -EINVAL : hda_set_volume((int)arg);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static long sys_sysctl(struct task *task, u64 op, u64 in_addr, u64 out_addr,
		       u64 outlen)
{
	u64 cr3 = read_cr3();
	(void)out_addr;
	(void)outlen;

	if (op == IRONOS_SYSCTL_POLICY_STATUS)
		return security_policy_ready() ? 1 : 0;
	if (op == IRONOS_SYSCTL_SCHED_DEMO)
		return 0;
	if (op == IRONOS_SYSCTL_POLICY_LOAD) {
		static char policy_text[16384];
		static const char persistent_path[] = "/iron/cfg/ironos.policy";
		char path[PATH_MAX];
		struct inode *inode;
		struct inode *saved;
		ssize_t n;
		size_t length = 0;
		int ret;

		ret = copy_normalized_path(task, in_addr, path, sizeof(path));
		if (ret < 0)
			return ret;
		inode = vfs_lookup_path(path, ramfs_root());
		if (!inode || !S_ISREG(inode->mode)) {
			return -ENOENT;
		}
		while (length < sizeof(policy_text)) {
			n = vfs_read(inode, policy_text + length,
				     sizeof(policy_text) - length, length);
			if (n < 0) {
				return (long)n;
			}
			if (!n)
				break;
			length += (size_t)n;
		}
		if (length == sizeof(policy_text)) {
			return -E2BIG;
		}
		ret = security_load_policy(policy_text, length);
		if (ret < 0) {
			return ret;
		}
		saved = vfs_lookup_path(persistent_path, ramfs_root());
		if (!saved) {
			if (!vfs_lookup_path("/iron/cfg", ramfs_root()))
				(void)vfs_mkdir(ramfs_root(), "/iron/cfg");
			saved = vfs_create_file(ramfs_root(), persistent_path);
		}
		if (!saved || vfs_write(saved, policy_text, length, 0) !=
		    (ssize_t)length || vfs_truncate(saved, length) < 0 ||
		    vfs_chmod(saved, 0600) < 0 ||
		    vfs_set_label(saved, "system_conf_t") < 0) {
			return -EIO;
		}
		return 0;
	}
	if (op == 100) {
#ifdef IRONOS_CI_AUTOTERM
		return 1;
#else
		return 0;
#endif
	}
	return -EINVAL;
}

static long sys_ftruncate(struct task *task, u64 handle, u64 length)
{
	struct task_file *file = file_handle(task, handle);
	long ret;

	if (!file || file->pipe || !file->inode)
		return -EBADF;
	if (!(file->flags & OPEN_WRITE))
		return -EBADF;
	ret = vfs_truncate(file->inode, length);
	if (ret < 0)
		return ret;
	if (task_file_pos_get(file) > length)
		task_file_pos_set(file, length);
	return 0;
}

static long sys_net_connect(u64 ip, u64 port, u64 timeout)
{
	u64 cr3 = read_cr3();
	long ret;

	net_wait_irq_on();
	ret = net_tcp_open((u32)ip, (u16)port, (u32)timeout);
	net_wait_irq_off();
	return ret;
}

static long sys_net_listen(u64 port)
{
	long ret;

	if (!port || port > 65535)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_tcp_listen((u16)port);
	net_wait_irq_off();
	return ret;
}

static long sys_net_accept(u64 fd, u64 timeout)
{
	long ret;

	net_wait_irq_on();
	ret = net_tcp_accept((int)fd, (u32)timeout);
	net_wait_irq_off();
	return ret;
}

static long sys_net_send(struct task *task, u64 fd, u64 addr, u64 len)
{
	u64 cr3 = read_cr3();
	u64 done = 0;
	char *kbuf = task->io_buf;

	if (!kbuf)
		return -EIO;
	while (done < len) {
		u64 chunk = len - done;
		long n;

		if (chunk > USER_IO_MAX)
			chunk = USER_IO_MAX;
		if (!user_range_mapped(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		memcpy(kbuf, (const void *)(uintptr_t)(addr + done), (size_t)chunk);
		net_wait_irq_on();
		n = net_tcp_send((int)fd, kbuf, (u32)chunk);
		net_wait_irq_off();
		if (n < 0)
			return done ? (long)done : n;
		done += chunk;
	}
	return (long)done;
}

static long sys_net_recv(struct task *task, u64 fd, u64 addr, u64 len,
			 u64 timeout)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	u64 chunk;
	long n;

	if (!kbuf)
		return -EIO;
	if (!len)
		return 0;
	chunk = len > USER_IO_MAX ? USER_IO_MAX : len;
	if (!user_range_mapped(cr3, addr, chunk))
		return -EFAULT;
	net_wait_irq_on();
	n = net_tcp_recv((int)fd, kbuf, (u32)chunk, (u32)timeout);
	net_wait_irq_off();
	if (n > 0)
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)n);
	return n;
}

static long sys_audit(u64 op, u64 addr, u64 cap)
{
	char *buf;
	u64 cr3 = read_cr3();
	int n;

	if (op & 1)
		audit_clear();
	buf = kmalloc(4096);
	if (!buf)
		return -ENOMEM;
	n = audit_format(buf, 4096);
	if (addr && cap) {
		size_t len = (size_t)n;

		if (len > cap)
			len = (size_t)cap;
		if (!user_range_mapped(cr3, addr, len)) {
			kfree(buf);
			return -EFAULT;
		}
		memcpy((void *)(uintptr_t)addr, buf, len);
	}
	kfree(buf);
	return n;
}

static long sys_flock(struct task *task, u64 handle, u64 op)
{
	struct task_file *file = file_handle(task, handle);

	if (!file || !file->inode)
		return -EBADF;
	return vfs_lock_file(file->inode, task->tgid, (int)op);
}

static long sys_file_lock_query(struct task *task, u64 handle, u64 type)
{
	struct task_file *file = file_handle(task, handle);
	u32 holder = 0;
	int conflict;

	if (!file || !file->inode)
		return -EBADF;
	if (type != VFS_LOCK_SH && type != VFS_LOCK_EX)
		return -EINVAL;
	conflict = vfs_lock_query(file->inode, task->tgid, (int)type,
				  &holder);
	if (conflict < 0)
		return conflict;
	if (!conflict)
		return 0;
	return ((long)holder << 8) | conflict;
}

static long sys_file_poll(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->pipe)
		return pipe_poll(file->pipe);
	if (file->inode)
		return 3;
	return -EBADF;
}

static long sys_net_poll(u64 fd)
{
	long ret;

	net_wait_irq_on();
	net_poll();
	ret = net_tcp_poll((int)fd);
	net_wait_irq_off();
	return ret;
}

static long sys_net_shutdown(u64 fd, u64 how)
{
	long ret;

	if (how > 2)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_tcp_shutdown((int)fd, (int)how);
	net_wait_irq_off();
	return ret < 0 ? -ENOTCONN : 0;
}

static long sys_net_close(u64 fd)
{
	u64 cr3 = read_cr3();

	net_wait_irq_on();
	net_tcp_close((int)fd);
	net_wait_irq_off();
	return 0;
}

static long sys_net_udp_socket(void)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_socket();
	net_wait_irq_off();
	return ret;
}

static long sys_net_udp_bind(u64 id, u64 port)
{
	long ret;

	if (port > 65535)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_udp_bind_socket((int)id, (u16)port);
	net_wait_irq_off();
	return ret;
}

static long sys_net_udp_sendto(struct task *task, u64 id, u64 ip, u64 port,
			       u64 addr, u64 len)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	long ret;

	if (!kbuf)
		return -EIO;
	if (!port || port > 65535 || len > NET_MTU - 20 - 8)
		return -EINVAL;
	if (len && !user_range_mapped(cr3, addr, len))
		return -EFAULT;
	if (len)
		memcpy(kbuf, (const void *)(uintptr_t)addr, (size_t)len);
	net_wait_irq_on();
	ret = net_udp_send_socket((int)id, (u32)ip, (u16)port, kbuf, (u32)len);
	net_wait_irq_off();
	return ret < 0 ? ret : (long)len;
}

static long sys_net_udp_recvfrom(struct task *task, u64 id, u64 addr,
				 u64 len, u64 timeout, u64 out_addr)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	u32 src_ip = 0;
	u16 src_port = 0;
	long ret;

	if (!kbuf)
		return -EIO;
	if (len > USER_IO_MAX)
		len = USER_IO_MAX;
	if (len && !user_range_mapped(cr3, addr, len))
		return -EFAULT;
	if (out_addr && !user_range_writable(cr3, out_addr, 8))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_udp_recv_socket((int)id, &src_ip, &src_port, kbuf,
				  (u32)len, (u32)timeout);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	if (ret)
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)ret);
	if (out_addr) {
		u32 out[2] = { src_ip, src_port };

		memcpy((void *)(uintptr_t)out_addr, out, sizeof(out));
	}
	return ret;
}

static long sys_net_udp_poll(u64 id)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_poll_socket((int)id);
	net_wait_irq_off();
	return ret;
}

static long sys_net_udp_close(u64 id)
{
	net_wait_irq_on();
	net_udp_close_socket((int)id);
	net_wait_irq_off();
	return 0;
}

static long sys_net_udp_local_port(u64 id)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_local_port_socket((int)id);
	net_wait_irq_off();
	return ret;
}

static long sys_net_dns(u64 host_addr, u64 out_addr)
{
	char host[256];
	u32 ip = 0;
	u64 cr3 = read_cr3();
	int ret;

	if (copy_user_path(host_addr, host, sizeof(host)) < 0)
		return -EFAULT;
	if (!user_range_mapped(cr3, out_addr, sizeof(ip)))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_dns_lookup(host, &ip, 3000);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, &ip, sizeof(ip));
	return 0;
}

static long sys_net_dns6(u64 host_addr, u64 out_addr)
{
	char host[256];
	u8 addr6[16];
	u64 cr3 = read_cr3();
	int ret;

	if (copy_user_path(host_addr, host, sizeof(host)) < 0)
		return -EFAULT;
	if (!user_range_mapped(cr3, out_addr, 16))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_dns_lookup6(host, addr6, 3000);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, addr6, 16);
	return 0;
}

struct desktop_perf_block {
	u64 full_frames;
	u64 region_frames;
	u64 cursor_frames;
	u64 full_us_total;
	u64 region_us_total;
	u64 last_full_us;
	u64 last_region_us;
};

static struct desktop_perf_block desktop_perf;
static int desktop_lock_request;
static int desktop_active;


#define CLIPBOARD_MAX IRONOS_CLIPBOARD_MAX
static char clipboard_data[CLIPBOARD_MAX + 1];
static size_t clipboard_len;

static long sys_clip_set(struct task *task, u64 addr, u64 len)
{
	u64 cr3 = read_cr3();

	(void)task;
	if (len > CLIPBOARD_MAX)
		return -EINVAL;
	if (len && (!addr || !user_range_mapped(cr3, addr, len)))
		return -EFAULT;
	if (len)
		memcpy(clipboard_data, (const void *)(uintptr_t)addr, len);
	clipboard_len = len;
	clipboard_data[len] = '\0';
	return (long)len;
}

static long sys_clip_get(struct task *task, u64 addr, u64 cap)
{
	u64 cr3 = read_cr3();
	size_t n = clipboard_len;

	(void)task;
	if (!cap)
		return (long)n;
	if (!addr || !user_range_mapped(cr3, addr, cap))
		return -EFAULT;
	if (n > cap)
		n = cap;
	if (n)
		memcpy((void *)(uintptr_t)addr, clipboard_data, n);
	return (long)n;
}

static long sys_desktop_cmd(struct task *task, u64 cmd, u64 in_addr, u64 out_addr,
			    u64 outlen)
{
	u64 cr3 = read_cr3();

	(void)task;
	if (cmd == 1) {
		if (in_addr) {
			struct desktop_perf_block block;

			if (!user_range_mapped(cr3, in_addr, sizeof(block)))
				return -EFAULT;
			memcpy(&block, (void *)(uintptr_t)in_addr, sizeof(block));
			desktop_perf = block;
			return 0;
		}
		if (!out_addr || outlen < sizeof(desktop_perf))
			return -EINVAL;
		if (!user_range_mapped(cr3, out_addr, sizeof(desktop_perf)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)out_addr, &desktop_perf,
		       sizeof(desktop_perf));
		return 0;
	}
	if (cmd == 2) {
		if (in_addr) {
			desktop_lock_request = 1;
			sched_wake_input();
			return desktop_active;
		}
		{
			int pending = desktop_lock_request;

			desktop_lock_request = 0;
			return pending;
		}
	}
	if (cmd == 3) {
		if (in_addr)
			desktop_active = 1;
		return desktop_active;
	}
	return -ENOSYS;
}

static long sys_redirect(struct task *task, u64 path_addr, u64 flags)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	if (!path_addr) {
		task->stdio.out_inode = 0;
		task->stdio.out_pos = 0;
		return 0;
	}
	if (flags & ~(u64)(OPEN_WRITE | OPEN_CREATE | OPEN_TRUNC))
		return -EINVAL;
	if (!(flags & OPEN_WRITE))
		return -EINVAL;
	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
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
	task->stdio.out_inode = inode;
	task->stdio.out_pos = (flags & OPEN_TRUNC) ? 0 : inode->size;
	ret = 0;

out:
	return ret;
}

#define SPAWN_ARG_MAX 16
#define SPAWN_ARG_LEN 128

struct user_spawn_io {
	s32 in_fd;
	s32 out_fd;
	u32 flags;
	char in_path[256];
	char out_path[256];
};

static int copy_spawn_args(struct task *task, u64 path_addr, u64 argv_addr,
			   char *path, size_t path_size,
			   char args[SPAWN_ARG_MAX][SPAWN_ARG_LEN],
			   char **argv, int *argc_out)
{
	u64 cr3 = read_cr3();
	int argc = 0;
	int ret;

	ret = copy_normalized_path(task, path_addr, path, path_size);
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
	*argc_out = argc;
	return 0;
}

static long sys_spawn(struct task *task, u64 path_addr, u64 argv_addr)
{
	char path[PATH_MAX];
	char args[SPAWN_ARG_MAX][SPAWN_ARG_LEN];
	char *argv[SPAWN_ARG_MAX + 1];
	int argc = 0;
	int ret;

	ret = copy_spawn_args(task, path_addr, argv_addr, path, sizeof(path),
			      args, argv, &argc);
	if (ret < 0)
		return ret;
	return user_exec_waited(path, argc, argv, task->tgid);
}

static long sys_spawn_io(struct task *task, u64 path_addr, u64 argv_addr,
			 u64 io_addr)
{
	char path[PATH_MAX];
	char args[SPAWN_ARG_MAX][SPAWN_ARG_LEN];
	char *argv[SPAWN_ARG_MAX + 1];
	struct user_spawn_io *req = 0;
	struct task_stdio stdio;
	struct inode *inode;
	char *file_path = 0;
	u64 cr3 = read_cr3();
	int argc = 0;
	int ret;

	req = kmalloc(sizeof(*req));
	file_path = kmalloc(PATH_MAX);
	if (!req || !file_path) {
		kfree(req);
		kfree(file_path);
		return -ENOMEM;
	}
	memset(&stdio, 0, sizeof(stdio));
	memset(req, 0, sizeof(*req));
	req->in_fd = -1;
	req->out_fd = -1;
	if (io_addr) {
		if (!user_range_mapped(cr3, io_addr, sizeof(*req))) {
			ret = -EFAULT;
			goto out;
		}
		memcpy(req, (const void *)(uintptr_t)io_addr, sizeof(*req));
	}
	if (req->flags & ~IRONOS_SPAWN_OUT_APPEND) {
		ret = -EINVAL;
		goto out;
	}
	if (req->in_fd >= 0 && req->in_path[0]) {
		ret = -EINVAL;
		goto out;
	}
	if (req->out_fd >= 0 && req->out_path[0]) {
		ret = -EINVAL;
		goto out;
	}
	ret = copy_spawn_args(task, path_addr, argv_addr, path, sizeof(path),
			      args, argv, &argc);
	if (ret < 0)
		goto out;
	if (req->in_fd >= 0) {
		struct task_file *f;

		if ((u64)req->in_fd >= TASK_FILE_MAX ||
		    !(f = file_handle(task, (u64)req->in_fd)) ||
		    !f->pipe || f->pipe_write) {
			ret = -EBADF;
			goto out;
		}
		stdio.stdin_pipe = f->pipe;
	}
	if (req->out_fd >= 0) {
		struct task_file *f;

		if ((u64)req->out_fd >= TASK_FILE_MAX ||
		    !(f = file_handle(task, (u64)req->out_fd)) ||
		    !f->pipe || !f->pipe_write) {
			ret = -EBADF;
			goto out;
		}
		stdio.stdout_pipe = f->pipe;
	}
	if (req->in_path[0]) {
		ret = normalize_path(task, req->in_path, file_path, PATH_MAX);
		if (ret < 0)
			goto out;
		inode = vfs_lookup_path(file_path, ramfs_root());
		if (!inode || !S_ISREG(inode->mode)) {
			ret = -ENOENT;
			goto out;
		}
		if (security_inode_permission(inode, MAY_READ) < 0) {
			ret = -EACCES;
			goto out;
		}
		stdio.in_inode = inode;
	}
	if (req->out_path[0]) {
		ret = normalize_path(task, req->out_path, file_path, PATH_MAX);
		if (ret < 0)
			goto out;
		inode = vfs_lookup_path(file_path, ramfs_root());
		if (inode) {
			if (!S_ISREG(inode->mode)) {
				ret = -EISDIR;
				goto out;
			}
			if (security_inode_permission(inode, MAY_WRITE) < 0) {
				ret = -EACCES;
				goto out;
			}
			if (!(req->flags & IRONOS_SPAWN_OUT_APPEND)) {
				ret = vfs_truncate(inode, 0);
				if (ret < 0)
					goto out;
			}
		} else {
			inode = vfs_create_file(ramfs_root(), file_path);
			if (!inode) {
				ret = -EACCES;
				goto out;
			}
			if (security_inode_permission(inode, MAY_WRITE) < 0) {
				ret = -EACCES;
				goto out;
			}
		}
		stdio.out_inode = inode;
		stdio.out_pos = (req->flags & IRONOS_SPAWN_OUT_APPEND) ?
			inode->size : 0;
	}
	if (stdio.stdin_pipe)
		pipe_dup(stdio.stdin_pipe, 0);
	if (stdio.stdout_pipe)
		pipe_dup(stdio.stdout_pipe, 1);
	ret = user_exec_stdio(path, argc, argv, task->tgid, &stdio);
	if (ret < 0) {
		if (stdio.stdin_pipe)
			pipe_close(stdio.stdin_pipe, 0);
		if (stdio.stdout_pipe)
			pipe_close(stdio.stdout_pipe, 1);
	}
out:
	kfree(file_path);
	kfree(req);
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
	case SYS_EXIT_GROUP:
		task_exit_group((u32)regs->rdi);
		return;

	case SYS_WRITE: {
		const char *buf = (const char *)(uintptr_t)regs->rdi;
		u64 len = regs->rsi;
		u64 addr = (u64)(uintptr_t)buf;
		u64 i = 0;
		char *kbuf = task->io_buf;
		u64 user_cr3 = read_cr3();

		if (!kbuf) {
			regs->rax = (u64)-1;
			return;
		}
		if (task->stdio.out_inode) {
			long n;

			if (!user_range_mapped_limit(user_cr3, addr, len,
						     USER_COPY_MAX)) {
				regs->rax = (u64)-1;
				return;
			}
			n = (long)vfs_write(task->stdio.out_inode,
					    (const void *)(uintptr_t)addr,
					    (size_t)len, task->stdio.out_pos);
			if (n < 0) {
				regs->rax = (u64)n;
				return;
			}
			task->stdio.out_pos += (u64)n;
			regs->rax = (u64)n;
			return;
		}
		if (task->stdio.stdout_pipe) {
			while (i < len) {
				u64 chunk = len - i;
				long n;

				if (chunk > USER_IO_MAX)
					chunk = USER_IO_MAX;
				if (!user_range_mapped(user_cr3, addr + i,
						       chunk)) {
					regs->rax = (u64)(i ? i : (u64)-1);
					return;
				}
				memcpy(kbuf, buf + i, (size_t)chunk);
				n = pipe_write(task->stdio.stdout_pipe, kbuf,
					       (u32)chunk);
				if (n < 0) {
					regs->rax = (u64)(i ? (long)i : n);
					return;
				}
				if (!n)
					break;
				i += (u64)n;
			}
			regs->rax = i;
			return;
		}
		while (i < len) {
			u64 chunk = len - i;

			if (chunk > USER_IO_MAX)
				chunk = USER_IO_MAX;
			if (!user_range_mapped(user_cr3, addr + i, chunk)) {
				regs->rax = (u64)-1;
				return;
			}
			memcpy(kbuf, buf + i, (size_t)chunk);
			console_write(kbuf, (size_t)chunk);
			i += chunk;
		}
		regs->rax = len;
		return;
	}

	case SYS_GETPID:
		regs->rax = task->tgid;
		return;

	case SYS_GETTID:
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

	case SYS_DUP:
		regs->rax = (u64)sys_dup(task, regs->rdi);
		return;

	case SYS_FSTAT:
		regs->rax = (u64)sys_fstat(task, regs->rdi, regs->rsi);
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

	case SYS_TKILL:
		regs->rax = (u64)sys_tkill(task, regs->rdi, regs->rsi);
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

	case SYS_RT_SIGACTION:
		regs->rax = (u64)sys_rt_sigaction(task, regs->rdi, regs->rsi,
						  regs->rdx, regs->r10);
		return;

	case SYS_SIGRETURN:
		if (task_sigreturn(task, regs) < 0)
			regs->rax = (u64)-EINVAL;
		return;

	case SYS_SIGPROCMASK:
		regs->rax = (u64)sys_sigprocmask(task, regs->rdi, regs->rsi,
						  regs->rdx);
		return;

	case SYS_SIGALTSTACK:
		regs->rax = (u64)sys_sigaltstack(task, regs->rdi, regs->rsi);
		return;

	case SYS_CLOCK_GETTIME:
		regs->rax = (u64)sys_clock_gettime(task, regs->rdi, regs->rsi);
		return;

	case SYS_GETRANDOM:
		regs->rax = (u64)sys_getrandom(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_TTY_SET_FG:
		regs->rax = (u64)sys_tty_set_fg(regs->rdi);
		return;
	case SYS_TTY_FEED:
		regs->rax = (u64)sys_tty_feed(regs->rdi);
		return;
	case SYS_TTY_ENABLE:
		regs->rax = (u64)sys_tty_enable(regs->rdi);
		return;
	case SYS_INPUT_POLL:
		regs->rax = (u64)sys_input_poll(regs->rdi, regs->rsi);
		return;
	case SYS_DISPLAY_INFO:
		regs->rax = (u64)sys_display_info(regs->rdi);
		return;
	case SYS_DISPLAY_MAP:
		regs->rax = (u64)sys_display_map();
		return;
	case SYS_AUTH_STATUS:
		regs->rax = (u64)sys_auth_status();
		return;
	case SYS_AUTH_ROOT_SETUP:
		regs->rax = (u64)sys_auth_root_setup(regs->rdi);
		return;
	case SYS_AUTH_LOGIN:
		regs->rax = (u64)sys_auth_login(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_WHOAMI:
		regs->rax = (u64)sys_auth_whoami(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_VERIFY_CURRENT:
		regs->rax = (u64)sys_auth_verify_current(regs->rdi);
		return;
	case SYS_AUTH_ADD_USER:
		regs->rax = (u64)sys_auth_add_user(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_DEL_USER:
		regs->rax = (u64)sys_auth_del_user(regs->rdi);
		return;
	case SYS_AUTH_PASSWD:
		regs->rax = (u64)sys_auth_passwd(regs->rdi, regs->rsi,
						 regs->rdx);
		return;
	case SYS_AUTH_ESCALATE:
		regs->rax = (u64)sys_auth_escalate(regs->rdi);
		return;
	case SYS_GETCRED:
		regs->rax = (u64)sys_getcred(regs->rdi);
		return;
	case SYS_SETCRED:
		regs->rax = (u64)sys_setcred(regs->rdi);
		return;
	case SYS_UMASK:
		regs->rax = (u64)sys_umask(task, regs->rdi);
		return;
	case SYS_CHMOD:
		regs->rax = (u64)sys_chmod(task, regs->rdi, regs->rsi);
		return;
	case SYS_CHOWN:
		regs->rax = (u64)sys_chown(task, regs->rdi, regs->rsi,
					   regs->rdx);
		return;
	case SYS_SETLABEL:
		regs->rax = (u64)sys_setlabel(task, regs->rdi, regs->rsi);
		return;
	case SYS_POWER:
		regs->rax = (u64)sys_power(task, regs->rdi);
		return;
	case SYS_SYSINFO:
		regs->rax = (u64)sys_sysinfo(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;
	case SYS_NET_CMD:
		regs->rax = (u64)sys_net_cmd(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;
	case SYS_HDA_CMD:
		regs->rax = (u64)sys_hda_cmd(regs->rdi, regs->rsi);
		return;
	case SYS_SYSCTL:
		regs->rax = (u64)sys_sysctl(task, regs->rdi, regs->rsi,
					    regs->rdx, regs->r10);
		return;
	case SYS_FTRUNCATE:
		regs->rax = (u64)sys_ftruncate(task, regs->rdi, regs->rsi);
		return;
	case SYS_NET_CONNECT:
		regs->rax = (u64)sys_net_connect(regs->rdi, regs->rsi, regs->rdx);
		return;
	case SYS_NET_SEND:
		regs->rax = (u64)sys_net_send(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;
	case SYS_NET_RECV:
		regs->rax = (u64)sys_net_recv(task, regs->rdi, regs->rsi,
					      regs->rdx, regs->r10);
		return;
	case SYS_NET_POLL:
		regs->rax = (u64)sys_net_poll(regs->rdi);
		return;
	case SYS_FILE_POLL:
		regs->rax = (u64)sys_file_poll(task, regs->rdi);
		return;
	case SYS_NET_CLOSE:
		regs->rax = (u64)sys_net_close(regs->rdi);
		return;
	case SYS_NET_SHUTDOWN:
		regs->rax = (u64)sys_net_shutdown(regs->rdi, regs->rsi);
		return;

	case SYS_NET_UDP_SOCKET:
		regs->rax = (u64)sys_net_udp_socket();
		return;

	case SYS_NET_UDP_BIND:
		regs->rax = (u64)sys_net_udp_bind(regs->rdi, regs->rsi);
		return;

	case SYS_NET_UDP_SENDTO:
		regs->rax = (u64)sys_net_udp_sendto(task, regs->rdi, regs->rsi,
						    regs->rdx, regs->rcx,
						    regs->r8);
		return;

	case SYS_NET_UDP_RECVFROM:
		regs->rax = (u64)sys_net_udp_recvfrom(task, regs->rdi,
						      regs->rsi, regs->rdx,
						      regs->rcx, regs->r8);
		return;

	case SYS_NET_UDP_POLL:
		regs->rax = (u64)sys_net_udp_poll(regs->rdi);
		return;

	case SYS_NET_UDP_CLOSE:
		regs->rax = (u64)sys_net_udp_close(regs->rdi);
		return;

	case SYS_NET_UDP_LOCAL_PORT:
		regs->rax = (u64)sys_net_udp_local_port(regs->rdi);
		return;

	case SYS_FILE_LOCK_QUERY:
		regs->rax = (u64)sys_file_lock_query(task, regs->rdi,
						     regs->rsi);
		return;

	case SYS_MADVISE:
		regs->rax = (u64)user_mem_advise(regs->rdi, regs->rsi,
						 (int)regs->rdx);
		return;

	case SYS_READLINK:
		regs->rax = (u64)sys_readlink(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;

	case SYS_MMAP_FILE_AT:
		regs->rax = (u64)sys_mmap_file_at(task, regs->rdi, regs->rsi,
						  regs->rdx, regs->r10);
		return;

	case SYS_GETCPU:
		regs->rax = (u64)smp_cpu_index();
		return;

	case SYS_UNIX_LISTEN:
		regs->rax = (u64)sys_unix_listen(task, regs->rdi, regs->rsi);
		return;

	case SYS_UNIX_CONNECT:
		regs->rax = (u64)sys_unix_connect(task, regs->rdi,
						  regs->rsi);
		return;

	case SYS_UNIX_ACCEPT:
		regs->rax = (u64)sys_unix_accept(task, regs->rdi,
						 regs->rsi);
		return;

	case SYS_UNIX_LISTENER_POLL:
		regs->rax = (u64)unix_listener_poll((long)regs->rdi);
		return;

	case SYS_UNIX_LISTENER_CLOSE:
		regs->rax = (u64)unix_listener_close((long)regs->rdi);
		return;

	case SYS_EXIT_FUTEX:
		sys_exit_futex(task, regs->rdi, regs->rsi);

	case SYS_GET_AFFINITY:
		regs->rax = (u64)sys_get_affinity(regs->rdi, regs->rsi);
		return;

	case SYS_SET_AFFINITY:
		regs->rax = (u64)sys_set_affinity(regs->rdi, regs->rsi);
		return;

	case SYS_SYMLINK:
		regs->rax = (u64)sys_symlink(task, regs->rdi, regs->rsi);
		return;

	case SYS_LSTAT:
		regs->rax = (u64)sys_lstat(task, regs->rdi, regs->rsi);
		return;

	case SYS_NET_LISTEN:
		regs->rax = (u64)sys_net_listen(regs->rdi);
		return;

	case SYS_NET_ACCEPT:
		regs->rax = (u64)sys_net_accept(regs->rdi, regs->rsi);
		return;
	case SYS_NET_DNS:
		regs->rax = (u64)sys_net_dns(regs->rdi, regs->rsi);
		return;
	case SYS_DESKTOP_CMD:
		regs->rax = (u64)sys_desktop_cmd(task, regs->rdi, regs->rsi,
						 regs->rdx, regs->r10);
		return;
	case SYS_CONSOLE_POLL:
		regs->rax = (u64)sys_console_poll(task, regs->rdi, regs->rsi);
		return;
	case SYS_TRYWAIT:
		regs->rax = (u64)sys_trywait(regs->rdi, regs->rsi);
		return;
	case SYS_TTY_SET_LOGIN:
		regs->rax = (u64)sys_tty_set_login(regs->rdi);
		return;
	case SYS_INPUT_WAIT:
		regs->rax = (u64)sys_input_wait(regs->rdi, regs->rsi,
						regs->rdx);
		return;
	case SYS_SETNICE:
		regs->rax = (u64)sys_setnice((u32)regs->rdi,
					     (s64)regs->rsi);
		return;
	case SYS_CONSOLE_GEN:
		regs->rax = (u64)sys_console_generation();
		return;
	case SYS_FSYNC:
		regs->rax = (u64)sys_fsync(task, regs->rdi);
		return;
	case SYS_STATFS:
		regs->rax = (u64)sys_statfs(task, regs->rdi, regs->rsi);
		return;
	case SYS_SYNC:
		regs->rax = (u64)sys_sync();
		return;
	case SYS_CLIP_SET:
		regs->rax = (u64)sys_clip_set(task, regs->rdi, regs->rsi);
		return;
	case SYS_CLIP_GET:
		regs->rax = (u64)sys_clip_get(task, regs->rdi, regs->rsi);
		return;
	case SYS_NET_DNS6:
		regs->rax = (u64)sys_net_dns6(regs->rdi, regs->rsi);
		return;
	case SYS_FLOCK:
		regs->rax = (u64)sys_flock(task, regs->rdi, regs->rsi);
		return;
	case SYS_AUDIT:
		regs->rax = (u64)sys_audit(regs->rdi, regs->rsi, regs->rdx);
		return;
	case SYS_SPAWN_IO:
		regs->rax = (u64)sys_spawn_io(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;
	case SYS_SETTIME:
		regs->rax = (u64)sys_settime(task, regs->rdi);
		return;
	case SYS_MPROTECT:
		regs->rax = (u64)sys_mprotect(regs->rdi, regs->rsi,
					     regs->rdx);
		return;
	case SYS_MUNMAP:
		regs->rax = (u64)sys_munmap(regs->rdi, regs->rsi);
		return;
	case SYS_FUTEX:
		regs->rax = (u64)sys_futex(task, regs->rdi, regs->rsi,
					  regs->rdx, regs->r10);
		return;
	case SYS_SET_FS_BASE:
		if (regs->rdi &&
		    (regs->rdi < USER_CODE_BASE || regs->rdi >= USER_REGION_END ||
		     !user_range_mapped(task->cr3, regs->rdi, 1)))
			regs->rax = (u64)-EINVAL;
		else
			regs->rax = (u64)task_set_fs_base(regs->rdi);
		return;
	case SYS_GET_FS_BASE:
		regs->rax = task_get_fs_base();
		return;
	case SYS_THREAD_CREATE:
		regs->rax = (u64)user_thread_create(regs->rdi, regs->rsi,
						    regs->rdx, regs->r10);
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