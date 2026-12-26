/* SPDX-License-Identifier: GPL-2.0 */
#include "syscall-internal.h"

struct task_file *file_handle(struct task *task, u64 handle)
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

struct task_file_pos *task_file_pos_new(u64 pos)
{
	struct task_file_pos *p = kmalloc(sizeof(*p));

	if (!p)
		return 0;
	p->refs = 1;
	p->pad = 0;
	p->pos = pos;
	return p;
}

u64 task_file_pos_get(struct task_file *file)
{
	return file->pos_ref ? file->pos_ref->pos : 0;
}

void task_file_pos_set(struct task_file *file, u64 pos)
{
	if (file->pos_ref)
		file->pos_ref->pos = pos;
}

void task_file_clear(struct task_file *file)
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

long sys_file_open(struct task *task, u64 addr, u64 flags)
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

long sys_file_read(struct task *task, u64 handle, u64 addr, u64 len)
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

long sys_file_write(struct task *task, u64 handle, u64 addr, u64 len)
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

long sys_file_close(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->inode)
		vfs_lock_release_inode(file->inode, task->tgid);
	task_file_clear(file);
	return 0;
}

s64 sys_file_seek(struct task *task, u64 handle, s64 offset,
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

long sys_mkdir(struct task *task, u64 addr)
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

long sys_unlink(struct task *task, u64 addr)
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

long sys_fsync(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->pipe)
		return 0;
	return vfs_fsync(file->inode);
}

long sys_sync(void)
{
	return vfs_fsync(NULL);
}

long sys_statfs(struct task *task, u64 addr, u64 out_addr)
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

long sys_stat_common(struct task *task, u64 addr, u64 out_addr,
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

long sys_stat(struct task *task, u64 addr, u64 out_addr)
{
	return sys_stat_common(task, addr, out_addr, 1);
}

long sys_lstat(struct task *task, u64 addr, u64 out_addr)
{
	return sys_stat_common(task, addr, out_addr, 0);
}

long sys_symlink(struct task *task, u64 target_addr, u64 link_addr)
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

long sys_readdir(struct task *task, u64 path_addr, u64 index,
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

long sys_chdir(struct task *task, u64 addr)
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

long sys_readlink(struct task *task, u64 path_addr, u64 buf_addr,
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

long sys_getcwd(struct task *task, u64 addr, u64 size)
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

long sys_rename(struct task *task, u64 old_addr, u64 new_addr)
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

long sys_rmdir(struct task *task, u64 addr)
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
