/* SPDX-License-Identifier: GPL-2.0 */
#include "syscall-internal.h"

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

long sys_clip_set(struct task *task, u64 addr, u64 len)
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

long sys_clip_get(struct task *task, u64 addr, u64 cap)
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

long sys_desktop_cmd(struct task *task, u64 cmd, u64 in_addr, u64 out_addr,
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

long sys_redirect(struct task *task, u64 path_addr, u64 flags)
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

long sys_spawn(struct task *task, u64 path_addr, u64 argv_addr)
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

long sys_spawn_io(struct task *task, u64 path_addr, u64 argv_addr,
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
